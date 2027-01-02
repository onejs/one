#ifndef PEACH_COMPOSITE_FRAME_PROGRAM_H_
#define PEACH_COMPOSITE_FRAME_PROGRAM_H_

#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "layer_types.h"
#include "glass_input.h"
#include "glass_rows.h"

// the fixed frame programs of the gpu render server (plans/peach/perf/gpu-render-server.md, design
// item 3): a layer's backing drawn as a textured quad under its transform and opacity, masked by
// its corner shape, with its shadow under it. portable against webgpu.h so the mac render thread
// and the browser compositor worker compile the same program. the caller owns the device, the
// thread and how backings reach it, and passes the proc table its thread calls through (dawn.node
// routes the global webgpu entry points to its wire client, so its render thread passes dawn's
// native procs); any type with DawnProcTable's member names serves.
namespace peach_composite {

// reads a commit table; false when it is malformed
bool readTable(const double* table, size_t length, Commit& out);

// samples the program at epochMs into its kernel's values and each layer's bound fields into a
// copy of its fields; true while the program can still move them
bool sampleLayers(Commit& commit, double epochMs, std::vector<Layer>& sampled);

// the core animation continuous corner of continuous_shape.h's kContinuousSdf, the same operations
// in wgsl
constexpr const char* kFrameShader = R"(
struct Quad {
  matrix: mat4x4f,
  source: vec4f,
)"
  // top left, top right, bottom right, bottom left
R"(
  radii: vec4f,
  size: vec2f,
  continuous: f32,
  opacity: f32,
  shadow: f32,
  sigma: f32,
  screen: f32,
  seam: f32,
  offset: vec2f,
  shift: vec2f,
  color: vec4f,
  inkPoint: vec4f,
  inkTransfer: vec4f,
  cutRect: vec4f,
  cutRadii: vec4f,
}
@group(0) @binding(0) var<uniform> quad: Quad;
@group(0) @binding(1) var backing: texture_2d<f32>;
@group(0) @binding(2) var linear: sampler;
@group(0) @binding(3) var platter: texture_2d<f32>;

struct Varyings {
  @builtin(position) position: vec4f,
  @location(0) local: vec2f,
}

@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> Varyings {
  let corner = vec2f(f32(index & 1u), f32(index >> 1u));
  let margin = select(0.0, 3.0 * quad.sigma, quad.shadow > 0.5);
  let offset = select(vec2f(0.0), quad.offset, quad.shadow > 0.5);
  let p = corner * (quad.size + 2.0 * margin) - margin;
  var out: Varyings;
  out.position = quad.matrix * vec4f(p + offset, 0.0, 1.0);
  out.local = p;
  return out;
}

fn toHalf(v: f32) -> f32 {
  if (abs(v) < 6.1e-5) { return 0.0; }
  return bitcast<f32>((bitcast<u32>(v) + 0x1000u) & 0xffffe000u);
}

fn continuousSdf(p: vec2f, halfSize: vec2f, radius: f32) -> f32 {
  let ap = abs(p);
  if (radius <= 0.0) {
    let dd = ap - halfSize;
    return max(dd.x, dd.y);
  }
  let cornerS = clamp(1.891557216644287 * (vec2f(1.5286649465560913) - halfSize / radius),
                      vec2f(0.0), vec2f(1.0));
  let rs = radius * 1.5286649465560913;
  let rm = rs + (radius - rs) * max(cornerS.x, cornerS.y);
  let q = ap - halfSize + rm;
  let u = max(vec2f(0.0), (ap - halfSize + rs) / rs);
  let mx = max(u.x, u.y);
  if (mx == 0.0) { return max(q.x, q.y) - rs; }
  let L = length(u);
  let t = min(u.x, u.y) / mx;
  let poly = (((-0.9260540008544922 * t + 3.1560099124908447) * t - 3.6412200927734375) * t +
              1.268030047416687) * t + 0.2685309946537018;
  let f = (L + 1.0) - 1.0 / (1.0 - t * t * clamp(L, 0.0, 1.0) * poly);
  let g = length(max(vec2f(0.0), u * 1.5286649 - 0.528665)) * 0.6541655659675598 + 0.3458344340324402;
  let a = f + (g - f) * cornerS.x;
  let b = f + (g - f) * cornerS.y;
  let sgn = select(-1.0, 1.0, u.y > u.x);
  let w = clamp(0.5 - sgn + sgn * t, 0.0, 1.0);
  return min(max(q.x, q.y), 0.0) + rs * toHalf(a + (b - a) * w - 1.0);
}

fn circularSdf(p: vec2f, halfSize: vec2f, radius: f32) -> f32 {
  let q = abs(p) - halfSize + radius;
  return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - radius;
}

)"
// abramowitz and stegun 7.1.26
R"(
fn erf(x: f32) -> f32 {
  let s = sign(x);
  let a = abs(x);
  let t = 1.0 / (1.0 + 0.3275911 * a);
  let y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t +
                 0.254829592) * t * exp(-a * a);
  return s * y;
}

fn applyCut(pos: vec2f, color: vec4f) -> vec4f {
  if (quad.cutRect.z <= 0.0) { return color; }
  let cHalf = quad.cutRect.zw * 0.5;
  let cp = pos - (quad.cutRect.xy + cHalf);
  let cPair = select(quad.cutRadii.wz, quad.cutRadii.xy, cp.y < 0.0);
  let cR = min(select(cPair.y, cPair.x, cp.x < 0.0), min(cHalf.x, cHalf.y));
  return color * clamp(0.5 + continuousSdf(cp, cHalf, cR), 0.0, 1.0);
}

@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
)"
  // a group samples its offscreen where the fragment lands; a backing samples its source rectangle
R"(
  let dimensions = vec2f(textureDimensions(backing));
  let uv = select((quad.source.xy + clamp(in.local, vec2f(0.0), quad.size) / quad.size * quad.source.zw) /
                  dimensions, (in.position.xy + quad.shift) / dimensions, quad.screen > 0.5);
  var texel = textureSample(backing, linear, uv);
  if (quad.inkPoint.z > 0.0 && quad.shadow < 0.5) {
    let rgb = textureSampleLevel(platter, linear, quad.inkPoint.xy, 0.0).rgb;
    let luma = dot(rgb, vec3f(0.299, 0.587, 0.114));
    let level = quad.inkTransfer.x + quad.inkTransfer.y * luma;
    let ink = clamp(vec3f(level) + (rgb - vec3f(luma)) * quad.inkTransfer.z, vec3f(0.0), vec3f(1.0));
    texel = vec4f(ink * texel.a, texel.a);
  }
  if (quad.shadow < 0.5 && all(quad.radii == vec4f(0.0))) {
    let pixel = max(vec2f(length(vec2f(dpdx(in.local.x), dpdy(in.local.x))),
                          length(vec2f(dpdx(in.local.y), dpdy(in.local.y)))), vec2f(1e-4));
    let mask = u32(quad.seam + 0.5);
    let dMin = vec2f(select(in.local.x, pixel.x, (mask & 1u) != 0u),
                     select(in.local.y, pixel.y, (mask & 4u) != 0u));
    let dMax = vec2f(select(quad.size.x - in.local.x, pixel.x, (mask & 2u) != 0u),
                     select(quad.size.y - in.local.y, pixel.y, (mask & 8u) != 0u));
)"
    // independent edges retain full coverage at a pixel-aligned square corner
R"(
    let edge = clamp(min(dMin, dMax) / pixel + vec2f(0.5), vec2f(0.0), vec2f(1.0));
    return applyCut(in.position.xy, texel * (quad.opacity * edge.x * edge.y));
  }
  let halfSize = quad.size * 0.5;
  let p = in.local - halfSize;
)"
  // each quadrant takes its corner, and the field is the same along both axes whichever it takes
R"(
  let pair = select(quad.radii.wz, quad.radii.xy, p.y < 0.0);
  let radius = min(select(pair.y, pair.x, p.x < 0.0), min(halfSize.x, halfSize.y));
  var d: f32;
  if (quad.continuous > 0.5) {
    d = continuousSdf(p, halfSize, radius);
  } else {
    d = circularSdf(p, halfSize, radius);
  }
  if (quad.shadow > 0.5) {
    let alpha = select(step(d, 0.0), 0.5 * (1.0 - erf(d / (quad.sigma * 1.4142135))), quad.sigma > 0.0);
    return applyCut(in.position.xy, quad.color * (alpha * quad.opacity));
  }
  let coverage = clamp(0.5 - d / max(length(vec2f(dpdx(d), dpdy(d))), 1e-4), 0.0, 1.0);
  return applyCut(in.position.xy, texel * (quad.opacity * coverage));
}
)";

// a quad every fragment of which kFrameShader would give full coverage and no cut or ink
constexpr const char* kCopyShader = R"(
struct Quad {
  matrix: mat4x4f,
  source: vec4f,
  radii: vec4f,
  size: vec2f,
  continuous: f32,
  opacity: f32,
}
@group(0) @binding(0) var<uniform> quad: Quad;
@group(0) @binding(1) var backing: texture_2d<f32>;
@group(0) @binding(2) var linear: sampler;

struct Varyings {
  @builtin(position) position: vec4f,
  @location(0) at: vec2f,
}

@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> Varyings {
  let corner = vec2f(f32(index & 1u), f32(index >> 1u));
  var out: Varyings;
  out.position = quad.matrix * vec4f(corner * quad.size, 0.0, 1.0);
  out.at = quad.source.xy + corner * quad.source.zw;
  return out;
}

@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  return textureSample(backing, linear, in.at / vec2f(textureDimensions(backing))) * quad.opacity;
}
)";

// one axis of a group's gaussian blur over its offscreen, two texels a sample through the linear
// filter
constexpr const char* kBlurShader = R"(
struct Blur {
  direction: vec2f,
  sigma: f32,
  taps: f32,
  origin: vec2f,
  invSize: vec2f,
}
@group(0) @binding(0) var<uniform> blur: Blur;
@group(0) @binding(1) var source: texture_2d<f32>;
@group(0) @binding(2) var linear: sampler;

@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

@fragment fn fragmentMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let dimensions = vec2f(textureDimensions(source));
  if (blur.sigma < 0.0) {
    if (blur.sigma < -1.5) {
      let uv = (position.xy - blur.origin) * blur.invSize;
      return textureSampleLevel(source, linear, uv, 0.0);
    }
    let u = position.xy * blur.invSize;
    let at = (blur.direction + u * blur.origin) / dimensions;
    let minUv = (blur.direction + vec2f(0.5)) / dimensions;
    let maxUv = (blur.direction + blur.origin - vec2f(0.5)) / dimensions;
    let h = 0.5 / dimensions;
    return 0.25 * (
      textureSampleLevel(source, linear, clamp(at + vec2f(-h.x, -h.y), minUv, maxUv), 0.0) +
      textureSampleLevel(source, linear, clamp(at + vec2f( h.x, -h.y), minUv, maxUv), 0.0) +
      textureSampleLevel(source, linear, clamp(at + vec2f(-h.x,  h.y), minUv, maxUv), 0.0) +
      textureSampleLevel(source, linear, clamp(at + vec2f( h.x,  h.y), minUv, maxUv), 0.0)
    );
  }
  let at = position.xy / dimensions;
  let normalize = blur.taps < 0.0;
  let taps = abs(blur.taps);
  var sum = textureSampleLevel(source, linear, at, 0.0);
  var total = 1.0;
  let k = -0.5 / (blur.sigma * blur.sigma);
  for (var i = 1.0; i <= taps; i += 2.0) {
    let w0 = exp(k * i * i);
    let w1 = exp(k * (i + 1.0) * (i + 1.0));
    let w = w0 + w1;
    let d = blur.direction * ((i * w0 + (i + 1.0) * w1) / w) / dimensions;
    let p0 = at + d;
    let p1 = at - d;
    if (!normalize || (p0.x >= 0.0 && p0.x <= 1.0 && p0.y >= 0.0 && p0.y <= 1.0)) {
      sum += textureSampleLevel(source, linear, p0, 0.0) * w;
      total += w;
    }
    if (!normalize || (p1.x >= 0.0 && p1.x <= 1.0 && p1.y >= 0.0 && p1.y <= 1.0)) {
      sum += textureSampleLevel(source, linear, p1, 0.0) * w;
      total += w;
    }
  }
  return sum / total;
}
)";

// a uikit material's recipe over its group's offscreen, blur.ts UI_MATERIAL_SKSL's operations
constexpr const char* kMaterialShader = R"(
struct Recipe {
  curve: vec4f,
  tint: vec4f,
)"
  // amount, saturation, brightness
R"(
  params: vec4f,
}
@group(0) @binding(0) var<uniform> recipe: Recipe;
@group(0) @binding(1) var source: texture_2d<f32>;
@group(0) @binding(2) var linear: sampler;

@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

fn f(t: f32) -> f32 {
  let u = 1.0 - t;
  return dot(recipe.curve, vec4f(u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t));
}

@fragment fn fragmentMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let s = textureSampleLevel(source, linear, position.xy / vec2f(textureDimensions(source)), 0.0);
  var c = s.rgb;
  var l = dot(c, vec3f(0.2126, 0.7152, 0.0722));
  let v = f(l);
  let amount = recipe.params.x;
  c = mix(c, vec3f(v), amount);
  l = mix(l, v, amount);
  c = l + recipe.params.y * (c - l) + recipe.params.z;
  if (recipe.tint.a > 0.0) { c = clamp(c, vec3f(0.0), vec3f(1.0)); }
  return vec4f(mix(c, recipe.tint.rgb, recipe.tint.a), s.a);
}
)";

// a color matrix group's recolor: what is under the group, unpremultiplied, through the matrix,
// mixed in by the group's coverage, keeping what is under it's alpha. a coverage weight of 2 (dark)
// or 3 (light) is ink that nothing may be under yet: it leaves its color, and lets through the share
// of a later backdrop its matrix keeps. where what is under it is no
// lighter than alt.w, alt's biases stand in for the rows' own
constexpr const char* kColorMatrixShader = R"(
struct Matrix {
  r: vec4f,
  g: vec4f,
  b: vec4f,
  alt: vec4f,
  weight: vec4f,
  coverageOrigin: vec2f,
}
@group(0) @binding(0) var<uniform> m: Matrix;
@group(0) @binding(1) var coverage: texture_2d<f32>;
@group(0) @binding(2) var under: texture_2d<f32>;

@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

@fragment fn fragmentMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let at = vec2i(position.xy);
  let dst = textureLoad(under, at, 0);
  let src = textureLoad(coverage, at - vec2i(m.coverageOrigin), 0);
  if (m.alt.w > 0.0 && m.alt.w < 1.0) {
    // adaptive plus uses the coverage parameters for the sampled strip.
    let darker = vec3f(m.r.w, m.g.w, m.b.w);
    var total = vec3f(0.0);
    var low = vec3f(0.0);
    var high = vec3f(0.0);
    var sum = 0.0;
    for (var i = 0; i < 30; i++) {
      let t = (f32(i) + 0.5) / 30.0;
      let q = m.weight.xy + (vec2f(t, fract(t * 11.0)) - vec2f(0.5)) * m.weight.zw;
      let c = textureLoad(under, vec2i(q), 0).rgb;
      total += c;
      let dx = (position.x - q.x) / m.weight.z;
      let w = exp(-2.2 * dx * dx);
      low += w * max(vec3f(0.0), c + darker);
      high += w * min(vec3f(1.0), c + m.alt.xyz);
      sum += w;
    }
    let luma = dot(total, vec3f(0.2126, 0.7152, 0.0722));
    let ink = select(high, low, luma > m.alt.w * 30.0) / sum;
    return vec4f(mix(dst.rgb, ink * dst.a, src.a), dst.a);
  }
  let d = select(vec3f(0.0), dst.rgb / dst.a, dst.a > 0.0);
  let bias = select(vec3f(m.r.w, m.g.w, m.b.w), m.alt.xyz,
                    dot(d, vec3f(0.2126, 0.7152, 0.0722)) <= m.alt.w);
  let v = clamp(vec3f(dot(m.r.xyz, d), dot(m.g.xyz, d), dot(m.b.xyz, d)) + bias, vec3f(0.0),
                vec3f(1.0));
  let weight = clamp(dot(m.weight, vec4f(d, 1.0)), 0.0, 1.0);
  let factor = select(weight * src.a, 1.0, m.alt.w < -1.5);
  var result = vec4f(mix(dst.rgb, v * dst.a, factor), dst.a);
  if (m.weight.w > 1.5) {
    let rows = vec3f(dot(m.r.xyz, vec3f(1.0)), dot(m.g.xyz, vec3f(1.0)), dot(m.b.xyz, vec3f(1.0)));
    var share = dot(rows, vec3f(1.0)) / 3.0;
    var ink = vec3f(m.r.w, m.g.w, m.b.w);
    if (m.weight.w > 2.5) {
      ink += rows;
      share = min(share, min(ink.r, min(ink.g, ink.b)));
      ink -= share;
    }
    result += vec4f(ink, 1.0 - share) * src.a * (1.0 - dst.a);
  }
  return result;
}
)";

// five vectors and the coverage origin, padded to the shader matrix alignment
using MatrixUniforms = float[24];

// one quad's uniforms, as the shader's Quad lays them out
struct QuadUniforms {
  float matrix[16];
  float source[4];
  float radii[4];
  float size[2];
  float continuous, opacity, shadow, sigma, screen;
  float seam;
  float offset[2];
  float shift[2];
  float color[4];
  float inkPoint[4];
  float inkTransfer[4];
  float cutRect[4];
  float cutRadii[4];
};
static_assert(sizeof(QuadUniforms) == 224, "the shader's Quad");
constexpr uint64_t kQuadStride = 256;

// the layer's layer-pixel to clip-space matrix on a width by height surface
inline void layerToClip(const Layer& layer, uint32_t width, uint32_t height, double* out, double ox = 0,
                        double oy = 0) {
  const double* f = layer.fields;
  const double s = f[kScale], ax = f[kAnchorX], ay = f[kAnchorY];
  // scale about the anchor, then the base matrix, then the translation
  const double local[16] = {s, 0, 0, 0, 0, s, 0, 0, 0, 0, 1, 0, ax - s * ax, ay - s * ay, 0, 1};
  const double moved[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, f[kTranslateX] - ox, f[kTranslateY] - oy, 0, 1};
  const double clip[16] = {2.0 / width, 0, 0, 0, 0, -2.0 / height, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1};
  double m[16];
  multiply(f + kMatrix, local, m);
  multiply(moved, m, m);
  multiply(clip, m, out);
}

template <class Procs>
class FrameProgram {
 public:
  FrameProgram(const Procs& procs, WGPUDevice device, WGPUTextureFormat target)
      : procs_(procs),
        device_(device),
        glass_(procs, device, target),
        cache_(sharedFor(procs, device, target)),
        format_(target) {
    procs_.deviceAddRef(device_);
    queue_ = procs_.deviceGetQueue(device_);
  }

  ~FrameProgram() {
    releaseOffscreens();
    releaseBound();
    if (uniforms_) procs_.bufferRelease(uniforms_);
    cache_.reset();
    procs_.queueRelease(queue_);
    procs_.deviceRelease(device_);
  }
  // drops the bind group of a view its owner is about to release. emdawnwebgpu's bind group holds
  // the javascript view, not the handle, so a freed handle's address can name the next view made
  void forget(WGPUTextureView view) {
    for (auto it = bound_.begin(); it != bound_.end();) {
      if (it->first.texture == view || it->first.ink == view) {
        procs_.bindGroupRelease(it->second.group);
        it = bound_.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = matrixBound_.begin(); it != matrixBound_.end();) {
      if (it->first.texture == view || it->first.ink == view) {
        procs_.bindGroupRelease(it->second.group);
        it = matrixBound_.erase(it);
      } else {
        ++it;
      }
    }
  }
  // the one program a picture's rounded corners and fades draw with
  void warmFrame() { warmQuad(static_cast<size_t>(QuadKind::plain)); }
  bool warmGlass(bool all = true, int atOnce = std::numeric_limits<int>::max()) {
    warmPipelines();
    return glass_.warm(all, atOnce);
  }

  // lets go of the offscreens, bind groups and glass captures, which the next encode makes again
  void trim() {
    releaseOffscreens(false);
    glass_.trim();
  }

  // frees the offscreens of a surface at rest, whose encodes no longer age them. every encode
  // that drew into them must be submitted.
  void releaseIdleOffscreens() {
    releaseOffscreens(true);
    glass_.trim(true);
  }

  // destroys textures retired during the submitted command batch
  void afterSubmit() { glass_.afterSubmit(); }

  FrameProgram(const FrameProgram&) = delete;
  FrameProgram& operator=(const FrameProgram&) = delete;

  static bool clearsOnly(const std::vector<Layer>& rows) {
    return rows.size() >= 2 && rows.front().fields[kKind] == kGroupLayer &&
           invisibleEnd(rows, 0, rows.size()) == rows.size() - 1;
  }

  // encodes the layers into the target texture (width by height pixels, usable as a copy
  // source and a texture binding), clearing it. textures[i] is the backing of layers[i], null to skip it. a group draws
  // the rows up to its end into an offscreen around its bounds, blurs it for a blur group,
  // then draws it through its own shape. a material row draws the published glass its kTexture
  // names over what is drawn under it. `content` moves whenever a backing's pixels may have changed.
  // returns whether this draw also presented the underlay.
  bool encode(WGPUCommandEncoder encoder, WGPUTexture texture, uint32_t width, uint32_t height,
              const std::vector<Layer>& layers, const std::vector<WGPUTextureView>& textures,
              const GlassMaterials& materials, uint64_t content, WGPUTexture singleBacking,
              WGPUTexture underlay = nullptr, bool preserveTarget = false) {
    if (offscreenWidth_ != width || offscreenHeight_ != height) trim();
    offscreenWidth_ = width;
    offscreenHeight_ = height;
    glass_.frame();
    if (!preserveTarget && layers.size() == 1 && fullBacking(layers.front(), singleBacking, width, height) &&
        copyBacking(encoder, texture, width, height, singleBacking)) {
      finishFrame();
      return false;
    }
    const bool clear = !preserveTarget && (!underlay || !matchesSurface(underlay, width, height) ||
        !copyBacking(encoder, texture, width, height, underlay));
    const auto view = procs_.textureCreateView(texture, nullptr);
    ops_.clear();
    staging_.clear();
    materialOps_.clear();
    backdropTrackers_.clear();
    backdropExtents_.clear();
    inkRows_.clear();
    displacementOps_.clear();
    colorMatrixOps_.clear();
    releaseHeld();
    materials_ = &materials;
    layers_ = &layers;
    textures_ = &textures;
    content_ = content;
    prefixHash_ = 1469598103934665603ull ^ content_;
    prefixHashed_ = 0;
    root_ = view;
    rootTexture_ = texture;
    // glass and displacement need surface coordinates. a variable blur only reads its crop.
    // perf: a color matrix reads the whole space of its parent, but its coverage and mask
    // need only the layer bounds. this avoids two full-screen stores per tinted button.
    whole_.assign(layers.size(), false);
    reading_.assign(layers.size(), false);
    noClipPass_.assign(layers.size(), false);
    std::vector<size_t> open;
    for (size_t i = 0; i < layers.size(); i++) {
      const double kind = layers[i].fields[kKind], effect = layers[i].fields[kTexture];
      if (kind == kBackingLayer && layers[i].fields[kInkMaterial] > 0)
        inkRows_.try_emplace(static_cast<uint32_t>(layers[i].fields[kInkMaterial]), SIZE_MAX);
      if (kind == kGroupLayer) open.push_back(i);
      if (kind == kGroupEnd && !open.empty()) open.pop_back();
      if (kind == kMaterialLayer ||
          (kind == kGroupLayer && (effect == kDisplacementGroup || effect == kUIMaterialGroup ||
                                   effect == kBackdropFilterGroup || recolors(effect)))) {
        const bool cropped = kind == kMaterialLayer && readsCrop(layers[i]);
        for (size_t group : open) {
          reading_[group] = true;
          if (!cropped && (group != i || !recolors(effect))) whole_[group] = true;
        }
      }
      if (kind == kGroupLayer && (effect == kDisplacementGroup || recolors(effect)))
        for (size_t group : open) noClipPass_[group] = true;
    }
    spaceWidth_ = width;
    spaceHeight_ = height;
    seeds_.clear();
    captureRows_.clear();
    size_t at = 0;
    const Target target{texture, view, 0, 0, width, height};
    // a surface containing only its unmodified backing already has the pixels of its offscreen.
    if (layers.size() == 3 && layers[0].fields[kKind] == kGroupLayer &&
        layers[0].fields[kTexture] == kSurfaceGroup && layers[0].fields[kEffectParams] == 0 &&
        layers[2].fields[kKind] == kGroupEnd && textures[1] && singleBacking != texture &&
        layers[0].fields[kWidth] == width && layers[0].fields[kHeight] == height &&
        fullBacking(layers[1], singleBacking, width, height)) {
      Layer surface = layers[0];
      std::copy_n(layers[1].fields + kSource, 4, surface.fields + kSource);
      Op draw{view, clear, false, {0, 0, width, height}, {}};
      quad(draw, surface, textures[1], target, false);
      ops_.push_back(std::move(draw));
    } else {
      build(layers, textures, at, layers.size(), target, clear, {0, 0, width, height});
    }
    bound();

    if (staging_.size() > capacity_) {
      releaseBound();
      if (uniforms_) procs_.bufferRelease(uniforms_);
      capacity_ = std::max<uint64_t>(staging_.size(), 8 * kQuadStride);
      WGPUBufferDescriptor bufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
      bufferDesc.size = capacity_;
      bufferDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
      uniforms_ = procs_.deviceCreateBuffer(device_, &bufferDesc);
    }
    if (!staging_.empty()) procs_.queueWriteBuffer(queue_, uniforms_, 0, staging_.data(), staging_.size());

    mergePasses();

    for (const Op& op : ops_) {
      if (op.material >= 0) {
        const MaterialOp& m = materialOps_[op.material];
        const GlassExtent extent =
            m.backdropSlot < backdropExtents_.size() ? backdropExtents_[m.backdropSlot] : GlassExtent{};
        glass_.encode(encoder, m.ordinal, m.backdropSlot, extent, m.generation, *m.material,
                      layers[m.row].fields, m.affine, m.clip, m.under, m.underTexture, m.underX,
                      m.underY, m.into, m.width, m.height,
                      {m.scratch.texture, m.scratch.view, m.scratch.width, m.scratch.height}, m.layered,
                      m.material->capture ? m.reads : m.area);
        if (m.ink.texture) {
          WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
          source.texture = m.layered ? m.scratch.texture : m.target;
          if (!m.layered) source.origin = {m.ink.x - m.into.x, m.ink.y - m.into.y, 0};
          WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
          destination.texture = m.ink.texture;
          WGPUExtent3D extent = {m.ink.width, m.ink.height, 1};
          procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
        }
        continue;
      }
      if (op.seed) {
        if (op.scissor[2] == 0 || op.scissor[3] == 0) continue;
        WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        source.texture = op.seedFrom;
        source.origin = {op.seedOrigin[0] + op.scissor[0], op.seedOrigin[1] + op.scissor[1], 0};
        WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        destination.texture = op.seed;
        destination.origin = {op.scissor[0], op.scissor[1], 0};
        const WGPUExtent3D extent = {op.scissor[2], op.scissor[3], 1};
        procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
        continue;
      }
      if (op.displacement >= 0) {
        const DisplacementOp& d = displacementOps_[op.displacement];
        glass_.displace(encoder, op.target, d.content, d.width, d.height,
                        layers[d.row].fields, d.affine, d.clip);
        continue;
      }
      const auto* matrix = op.colorMatrix < 0 ? nullptr : &colorMatrixOps_[op.colorMatrix];
      if (!matrix && op.draws.empty() && !op.clear) continue;
      const auto recolor = matrix ? prepareRecolor(encoder, op, *matrix) : nullptr;
      WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
      attachment.view = op.target;
      attachment.loadOp = op.clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
      attachment.storeOp = WGPUStoreOp_Store;
      attachment.clearValue = {0, 0, 0, 0};
      WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
      passDesc.colorAttachmentCount = 1;
      passDesc.colorAttachments = &attachment;
      WGPURenderPassEncoder pass = procs_.commandEncoderBeginRenderPass(encoder, &passDesc);
      uint32_t activeScissor[4] = {op.scissor[0], op.scissor[1], op.scissor[2], op.scissor[3]};
      bool scissorSet = false;
      if (matrix || op.draws.empty()) {
        procs_.renderPassEncoderSetScissorRect(pass, activeScissor[0], activeScissor[1], activeScissor[2],
                                               activeScissor[3]);
        scissorSet = true;
      }
      if (matrix) {
        procs_.renderPassEncoderSetPipeline(pass, colorMatrixPipeline());
        procs_.renderPassEncoderSetBindGroup(pass, 0, recolor, 1, &matrix->uniforms);
        procs_.renderPassEncoderDraw(pass, 3, 1, 0, 0);
      }
      WGPURenderPipeline activePipeline = nullptr;
      for (const Draw& draw : op.draws) {
        const uint32_t* sc = draw.hasScissor ? draw.scissor : op.scissor;
        if (sc[2] == 0 || sc[3] == 0) continue;
        if (!scissorSet || std::memcmp(activeScissor, sc, sizeof(activeScissor)) != 0) {
          std::memcpy(activeScissor, sc, sizeof(activeScissor));
          procs_.renderPassEncoderSetScissorRect(pass, activeScissor[0], activeScissor[1], activeScissor[2],
                                                 activeScissor[3]);
          scissorSet = true;
        }
        if (const auto pipeline = drawPipeline(op, draw); pipeline != activePipeline) {
          activePipeline = pipeline;
          procs_.renderPassEncoderSetPipeline(pass, pipeline);
        }
        const auto group = bindGroup(draw.texture, draw.ink ? draw.ink : draw.texture);
        procs_.renderPassEncoderSetBindGroup(pass, 0, group, 1, &draw.offset);
        procs_.renderPassEncoderDraw(pass, op.blur || op.recipe ? 3 : 4, 1, 0, 0);
      }
      procs_.renderPassEncoderEnd(pass);
      procs_.renderPassEncoderRelease(pass);
    }
    finishFrame();
    procs_.textureViewRelease(view);
    return !clear;
  }

 private:
  enum class QuadKind : size_t { plain, mask, blur, material, copy, firstCopy, count };
  static constexpr size_t kQuadKinds = static_cast<size_t>(QuadKind::count);

  // a tile gpu stores and reloads a target around every pass, so draws into a target join its last
  // pass, scissors and all. that pass moves down to them, past offscreens that neither read the
  // target nor redraw what it samples
  void mergePasses() {
    const auto reads = [](const Op& op, WGPUTextureView view) {
      return std::any_of(op.draws.begin(), op.draws.end(),
                         [&](const Draw& draw) { return draw.texture == view || draw.ink == view; });
    };
    for (size_t i = 1; i < ops_.size(); ++i) {
      Op& op = ops_[i];
      if (!op.plain() || op.clear || op.draws.empty()) continue;
      for (size_t j = i; j-- > 0;) {
        Op& prior = ops_[j];
        if (prior.plain() && prior.draws.empty() && !prior.clear) continue;
        if (prior.target == op.target) {
          // perf: draw the quads immediately following a tint in its pass. the
          // backdrop copy stays before it and the screen needs one less reload.
          if (prior.colorMatrix >= 0 && j + 1 == i) {
            prior.draws = std::move(op.draws);
            op.draws.clear();
            break;
          }
          if (!prior.plain()) break;
          bool redrawn = false;
          for (size_t k = j + 1; k < i && !redrawn; ++k)
            redrawn = (ops_[k].clear || !ops_[k].draws.empty()) && reads(prior, ops_[k].target);
          if (redrawn) break;
          prior.draws.insert(prior.draws.end(), op.draws.begin(), op.draws.end());
          op.draws = std::move(prior.draws);
          op.clear = prior.clear;
          prior.draws.clear();
          prior.clear = false;
          break;
        }
        if (prior.fixed() || reads(prior, op.target)) break;
      }
    }
  }

  bool fullBacking(const Layer& layer, WGPUTexture source, uint32_t width, uint32_t height) {
    if (!source) return false;
    const double* f = layer.fields;
    if (f[kKind] != kBackingLayer || f[kOpacity] != 1 || f[kScale] != 1 ||
        f[kTranslateX] != 0 || f[kTranslateY] != 0 || f[kWidth] != width || f[kHeight] != height ||
        f[kSource] != 0 || f[kSource+1] != 0 || f[kSource+2] != width || f[kSource+3] != height ||
        f[kRadius] != 0 || f[kCornerRadii] != 0 || f[kCornerRadii+1] != 0 || f[kCornerRadii+2] != 0 ||
        f[kShadowColor+3] != 0 || f[kInkMaterial] > 0 || f[kBackingSeam] != 0)
      return false;
    static constexpr double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return std::equal(identity, identity + 16, f + kMatrix) &&
        matchesSurface(source, width, height);
  }

  bool matchesSurface(WGPUTexture source, uint32_t width, uint32_t height) {
    return procs_.textureGetFormat(source) == format_ && procs_.textureGetWidth(source) == width &&
        procs_.textureGetHeight(source) == height && procs_.textureGetSampleCount(source) == 1 &&
        procs_.textureGetDepthOrArrayLayers(source) == 1;
  }

  bool copyBacking(WGPUCommandEncoder encoder, WGPUTexture target, uint32_t width, uint32_t height,
                   WGPUTexture source) {
    if (source == target || !(procs_.textureGetUsage(source) & WGPUTextureUsage_CopySrc) ||
        !(procs_.textureGetUsage(target) & WGPUTextureUsage_CopyDst) ||
        procs_.textureGetFormat(target) != format_ || procs_.textureGetSampleCount(target) != 1 ||
        procs_.textureGetDepthOrArrayLayers(target) != 1)
      return false;
    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = source;
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = target;
    const WGPUExtent3D size = {width, height, 1};
    procs_.commandEncoderCopyTextureToTexture(encoder, &src, &dst, &size);
    return true;
  }

  void finishFrame() {
    glass_.flush();
    // a bind group holds its view, so a view no draw used this encode lets go of its texture
    for (auto it = bound_.begin(); it != bound_.end();) {
      if (it->second.used) {
        it->second.used = false;
        ++it;
      } else {
        procs_.bindGroupRelease(it->second.group);
        it = bound_.erase(it);
      }
    }
    for (auto it = matrixBound_.begin(); it != matrixBound_.end();) {
      if (it->second.used) {
        it->second.used = false;
        ++it;
      } else {
        procs_.bindGroupRelease(it->second.group);
        it = matrixBound_.erase(it);
      }
    }
    // an offscreen no group drew into for a while goes; its bind group went with the encode it
    // last drew in
    for (auto it = pool_.begin(); it != pool_.end();) {
      if (it->used) {
        it->busy = false;
        it->used = false;
        it->idle = 0;
        ++it;
      } else if (++it->idle > kPoolIdleEncodes) {
        procs_.textureViewRelease(it->offscreen.view);
        procs_.textureDestroy(it->offscreen.texture);
        procs_.textureRelease(it->offscreen.texture);
        it = pool_.erase(it);
      } else {
        ++it;
      }
    }
  }

  struct Draw {
    uint32_t offset;
    WGPUTextureView texture;
    WGPUTextureView ink = nullptr;
    uint32_t scissor[4] = {0, 0, 0, 0};
    bool hasScissor = false;
    // kCopyShader draws it
    bool copy = false;
  };
  // a render pass: its target, whether it clears it, its scissor and its draws, or a material
  // row's glass (materialOps_[material]) drawn into its target
  struct Op {
    WGPUTextureView target;
    bool clear;
    bool blur;
    uint32_t scissor[4];
    std::vector<Draw> draws;
    int material = -1;
    int displacement = -1;
    int colorMatrix = -1;
    // a copy of seedFrom as it stands into this texture, in place of a pass: its scissor in
    // this texture, read from seedOrigin on in seedFrom
    WGPUTexture seed = nullptr;
    WGPUTexture seedFrom = nullptr;
    uint32_t seedOrigin[2] = {0, 0};
    // a mask's dst-in draws or a material recipe's pass, in place of quads or a blur
    bool mask = false;
    bool recipe = false;
    // reads or copies textures its draws do not name
    bool fixed() const { return material >= 0 || seed || displacement >= 0 || colorMatrix >= 0; }
    bool plain() const { return !fixed() && !blur && !mask && !recipe; }
  };
  struct ColorMatrixOp {
    WGPUTexture target;
    WGPUTextureView coverage;
    uint32_t uniforms;
    // non-null to read directly from this view instead of copying target into under_
    WGPUTextureView sourceView = nullptr;
    std::array<uint32_t, 4> sourceRect{};
  };
  struct DisplacementOp {
    size_t row;
    WGPUTexture content;
    uint32_t width, height;
    double affine[6], clip[4];
  };
  struct Target {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
    uint32_t x = 0, y = 0, width = 0, height = 0;
    WGPUTextureView reads = nullptr;
    WGPUTexture readsTexture = nullptr;
    // the surface pixel at the corner of the texture it reads
    uint32_t readsX = 0, readsY = 0;
    // seeds_ entries filling this texture and the one it reads; -1 for one whole by construction
    int seed = -1, readsSeed = -1;
  };
  struct MaterialOp {
    size_t row, ordinal;
    size_t backdropSlot = 0;
    uint64_t generation;
    const GlassMaterial* material;
    WGPUTexture target;
    // what it samples: the target it draws into as the rows before it leave it
    WGPUTextureView under;
    WGPUTexture underTexture;
    uint32_t width, height;
    double affine[6], clip[4];
    bool layered;
    // the surface pixels the glass draws (left, top, right, bottom)
    int area[4];
    // the target, and the surface pixel at the corner of what it samples
    GlassTarget into;
    int underX = 0, underY = 0;
    // where it draws them instead, from area's corner on, when it is layered or they are a small
    // part of the target
    Target scratch;
    Target ink;
    // a capture's pixels of what is under it that its variable blurs sample
    int reads[4] = {0, 0, 0, 0};
  };
  struct BackdropTracker {
    size_t slot = 0;
    uint64_t generation = 0;
    bool dirtyAll = false;
    std::vector<std::array<int, 4>> dirty;
  };
  // a seeded group's copy of what is under it, brought over only where its readers sample it:
  // its own quad, the glass in it and the seeded groups in it (left, top, right, bottom)
  struct Seed {
    size_t op;
    // the seed filling the texture it copies from
    int parent;
    uint32_t width, height;
    // where its corner falls in that texture, and that texture's size
    int fromX, fromY;
    uint32_t fromWidth, fromHeight;
    bool whole = false;
    int region[4] = {0, 0, 0, 0};
    std::vector<size_t> captures;
  };
  struct Offscreen {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
  };
  struct Pooled {
    Offscreen offscreen;
    uint32_t width, height;
    bool busy = false, used = false;
    int idle = 0;
  };
  struct Bound {
    WGPUBindGroup group = nullptr;
    bool used = false;
  };

  struct Cut {
    float rect[4] = {};
    float radii[4] = {};
    bool active() const { return rect[2] > 0.0f && rect[3] > 0.0f; }
  };

  static size_t groupEnd(const std::vector<Layer>& layers, size_t group, size_t end,
                         bool keepMaterials = false) {
    int depth = 1;
    for (size_t at = group + 1; at < end; at++) {
      const double kind = layers[at].fields[kKind];
      if (kind == kGroupLayer) ++depth;
      else if (kind == kGroupEnd && --depth == 0) return at;
      else if (keepMaterials && kind == kMaterialLayer) return group;
    }
    return end;
  }

  // perf: a hidden surface drops its final quad. skip building and blurring the
  // whole surface on tab switches unless another layer could use its ink or capture.
  static size_t invisibleEnd(const std::vector<Layer>& layers, size_t at, size_t end) {
    const auto& layer = layers[at];
    if (layer.fields[kTexture] == kSurfaceGroup && layer.fields[kOpacity] <= 0 && !shadowed(layer))
      return groupEnd(layers, at, end, true);
    return at;
  }

  // the rows from `at` up to `end` (or their group's end) into `target`, as passes in ops_;
  // `scissor` is in surface pixels
  void build(const std::vector<Layer>& layers, const std::vector<WGPUTextureView>& textures, size_t& at,
             size_t end, const Target& target, bool clear, const std::array<uint32_t, 4>& scissor,
             const Cut& cut = {}) {
    const std::array<uint32_t, 4> own = local(target, scissor);
    Op current{target.view, clear, false, {own[0], own[1], own[2], own[3]}, {}};
    const auto flush = [&] {
      if (current.draws.empty() && !current.clear) return;
      ops_.push_back(std::move(current));
      current = Op{target.view, false, false, {own[0], own[1], own[2], own[3]}, {}};
    };
    for (; at < end; at++) {
      const Layer& layer = layers[at];
      const double kind = layer.fields[kKind];
      if (kind == kGroupEnd) break;
      if (kind == kBackingLayer && textures[at]) {
        quad(current, layer, textures[at], target, false, 0, 0, cut);
      } else if (kind == kMaterialLayer) {
        releaseHeld();
        material(current, at, target, scissor, cut);
      } else if (kind == kGroupLayer) {
        const double effect = layer.fields[kTexture];
        if (const size_t close = invisibleEnd(layers, at, end); close != at) {
          at = close;
          continue;
        }
        if (effect == kBlurGroup && layer.fields[kEffectParams] <= 0.0 &&
            layer.fields[kOpacity] == 1.0 && layer.fields[kShadowSigma] == 0.0 &&
            layer.fields[kShadowColor + 3] == 0.0 && layer.fields[kRecolor + 10] <= 0.0 &&
            (!reading_[at] || !target.reads || target.reads == target.view)) {
          ++at;
          const bool passClear = current.clear && current.draws.empty();
          if (passClear) current.clear = false;
          else flush();
          build(layers, textures, at, end, target, passClear, scissor, cut);
          continue;
        }
        if (effect == kClipDifferenceGroup && !cut.active() && !noClipPass_[at] &&
            (!reading_[at] || !target.reads || target.reads == target.view)) {
          std::array<uint32_t, 4> childScissor{};
          Cut childCut{};
          if (passthroughClipDifferenceGroup(layer, scissor, target, childScissor, childCut)) {
            if (childScissor[2] == 0 || childScissor[3] == 0) {
              at = groupEnd(layers, at, end);
              continue;
            }
            ++at;
            const bool passClear = current.clear && current.draws.empty() && childScissor == scissor;
            if (passClear) current.clear = false;
            else flush();
            build(layers, textures, at, end, target, passClear, childScissor, childCut);
            continue;
          }
        }
        if (effect == kPlainGroup && (!reading_[at] || !target.reads || target.reads == target.view)) {
          std::array<uint32_t, 4> childScissor{};
          if (passthroughPlainGroup(plainGroupQuad(layer), scissor, childScissor)) {
            if (childScissor[2] == 0 || childScissor[3] == 0) {
              at = groupEnd(layers, at, end);
              continue;
            }
            ++at;
            const bool passClear = current.clear && current.draws.empty() && childScissor == scissor;
            if (passClear) current.clear = false;
            else flush();
            build(layers, textures, at, end, target, passClear, childScissor, cut);
            continue;
          }
        }
        if (reading_[at]) releaseHeld();
        if (effect == kPlainGroup && !reading_[at] && !shadowed(layer)) {
          size_t close = at + 1, only = 0, drawn = 0;
          for (; close < end && layers[close].fields[kKind] == kBackingLayer; ++close)
            if (textures[close] && (layers[close].fields[kOpacity] > 0 || shadowed(layers[close]))) {
              only = close;
              ++drawn;
            }
          if (close < end && layers[close].fields[kKind] == kGroupEnd && drawn <= 1) {
            Layer row = layers[only];
            if (!drawn || foldPlainGroup(plainGroupQuad(layer), row)) {
              if (drawn) quad(current, row, textures[only], target, false, 0, 0, cut);
              at = close;
              continue;
            }
          }
        }
        flush();
        // a color matrix or displacement reads its target wherever it draws
        if (target.seed >= 0 && effect != kPlainGroup && effect != kMaskGroup && effect != kBlurGroup &&
            effect != kSurfaceGroup && effect != kBackdropFilterGroup && effect != kUIMaterialGroup &&
            effect != kClipDifferenceGroup)
          seeds_[target.seed].whole = true;
        if (effect == kBackdropFilterGroup) {
          const size_t group = at;
          at = groupEnd(layers, group, end);
          const std::array<uint32_t, 4> bounds = groupBounds(layer, 0);
          const std::array<uint32_t, 4> srcRect = local(target, bounds);
          const double bSigma = layer.fields[kEffectParams];
          const int flags = static_cast<int>(layer.fields[kEffectParams + 1]);
          const bool hasMatrix = (flags & 1) != 0;
          const bool matrixBefore = (flags & 2) != 0;
          if (srcRect[2] > 0 && srcRect[3] > 0 && (bSigma > 0 || hasMatrix)) {
            const uint32_t bx = target.x + srcRect[0], by = target.y + srcRect[1];
            const uint32_t bw = srcRect[2], bh = srcRect[3];
            Target content = take(bw, bh, bx, by);
            Target spare = take(bw, bh, bx, by);
            sample(target.seed, {static_cast<int>(srcRect[0]), static_cast<int>(srcRect[1]),
                                 static_cast<int>(srcRect[0] + bw), static_cast<int>(srcRect[1] + bh)});
            Op seed{content.view, false, false, {0, 0, bw, bh}, {}};
            seed.seed = content.texture;
            seed.seedFrom = target.texture;
            seed.seedOrigin[0] = srcRect[0];
            seed.seedOrigin[1] = srcRect[1];
            ops_.push_back(std::move(seed));
            const std::array<uint32_t, 4> full{0, 0, bw, bh};
            Target* cur = &content;
            Target* next = &spare;
            auto runMatrix = [&]() {
              MatrixUniforms uniforms{};
              for (int k = 0; k < 12; k++) uniforms[k] = static_cast<float>(layer.fields[kRecolor + k]);
              uniforms[15] = -2.0f;
              Op mat{next->view, true, false, {0, 0, bw, bh}, {}};
              mat.colorMatrix = static_cast<int>(colorMatrixOps_.size());
              colorMatrixOps_.push_back({cur->texture, cur->view, stage(uniforms, sizeof(uniforms)), cur->view});
              ops_.push_back(std::move(mat));
              std::swap(cur, next);
            };
            if (hasMatrix && matrixBefore) runMatrix();
            if (bSigma > 0) {
              blurRegion(*cur, *next, full, bSigma, true);
            }
            if (hasMatrix && !matrixBefore) runMatrix();
            quad(current, layers[group], cur->view, target, true,
                 static_cast<double>(target.x) - cur->x, static_cast<double>(target.y) - cur->y, cut);
            release(content);
            release(spare);
          }
          continue;
        }
        const bool surface = effect == kSurfaceGroup;
        const double scale = surface ? std::hypot(layer.fields[kMatrix], layer.fields[kMatrix + 1]) : 1;
        const double kScaleAbs = std::abs(layer.fields[kScale]);
        const double blurScaleX = effect == kBlurGroup
            ? std::hypot(layer.fields[kMatrix], layer.fields[kMatrix + 1]) * kScaleAbs : 1.0;
        const double blurScaleY = effect == kBlurGroup
            ? std::hypot(layer.fields[kMatrix + 4], layer.fields[kMatrix + 5]) * kScaleAbs : 1.0;
        const double sigmaX = surface ? (scale > 0 ? layer.fields[kEffectParams] / scale : 0)
                                      : effect == kBlurGroup ? layer.fields[kEffectParams] * blurScaleX
                                      : effect == kUIMaterialGroup ? layer.fields[kEffectParams] : 0;
        const double sigmaY = effect == kBlurGroup ? layer.fields[kEffectParams] * blurScaleY : sigmaX;
        const double sigma = std::max(sigmaX, sigmaY);
        const Layer groupQuad = effect == kPlainGroup ? plainGroupQuad(layer) : layer;
        const std::array<uint32_t, 4> bounds = surface
            ? std::array<uint32_t, 4>{0, 0, static_cast<uint32_t>(layer.fields[kWidth]), static_cast<uint32_t>(layer.fields[kHeight])}
            : groupBounds(groupQuad, 3 * sigma + 1);
        const size_t group = at++;
        const bool masked = effect == kMaskGroup && at < end && layers[at].fields[kKind] == kBackingLayer;
        const size_t mask = masked ? at++ : 0;
        const bool tinted = layer.fields[kRecolor + 10] > 0;
        Target content = surface ? take(bounds[2], bounds[3], 0, 0)
                                 : acquire(group, reading_[group] ? withCrops(group, bounds) : bounds, sigma);
        const bool spared = sigma > 0 || recolors(effect) || effect == kUIMaterialGroup;
        const Target spare = !spared ? content
            : surface ? take(bounds[2], bounds[3], 0, 0)
            : take(content.width, content.height, content.x, content.y);
        // a group that holds a backdrop reader, or whose effect reads what is under it, starts as
        // that: its readers sample it as the rows before them leave it, as they would the root
        // target, and its quad puts the same pixels back wherever no row drew
        const bool seeded = !surface && seeds(effect) && reading_[group];
        content.reads = surface || seeded ? content.view : target.reads;
        content.readsTexture = surface || seeded ? content.texture : target.readsTexture;
        content.readsX = surface || seeded ? content.x : target.readsX;
        content.readsY = surface || seeded ? content.y : target.readsY;
        const int fromX = static_cast<int>(content.x) - static_cast<int>(target.x);
        const int fromY = static_cast<int>(content.y) - static_cast<int>(target.y);
        if (seeded) {
          content.seed = static_cast<int>(seeds_.size());
          seeds_.push_back({ops_.size(), target.seed, content.width, content.height, fromX, fromY, target.width, target.height});
          // its quad reads its bounds; a shadow or another effect reads past them
          const double* own = layers[group].fields;
          if ((effect == kPlainGroup || effect == kMaskGroup || effect == kClipDifferenceGroup) &&
              own[kShadowSigma] <= 0 && own[kShadowColor + 3] <= 0) {
            const std::array<uint32_t, 4> drawn = local(content, bounds);
            sample(content.seed, {static_cast<int>(drawn[0]), static_cast<int>(drawn[1]),
                                  static_cast<int>(drawn[0] + drawn[2]), static_cast<int>(drawn[1] + drawn[3])});
          } else {
            seeds_[content.seed].whole = true;
          }
        }
        content.readsSeed = seeded ? content.seed : surface ? -1 : target.readsSeed;
        if (seeded) {
          Op seed{content.view, false, false, {0, 0, content.width, content.height}, {}};
          seed.seed = content.texture;
          seed.seedFrom = target.texture;
          seed.seedOrigin[0] = fromX;
          seed.seedOrigin[1] = fromY;
          ops_.push_back(std::move(seed));
        }
        // a surface's rows are in its own pixels: its groups size and clamp to it, not the frame
        const uint32_t outerWidth = spaceWidth_, outerHeight = spaceHeight_;
        if (surface) {
          spaceWidth_ = bounds[2];
          spaceHeight_ = bounds[3];
        }
        Cut innerCut{};
        Cut outCut = cut;
        if (effect == kClipDifferenceGroup) {
          if (cut.active()) computeClipDifferenceCut(layers[group], content, innerCut);
          else computeClipDifferenceCut(layers[group], target, outCut);
        }
        build(layers, textures, at, end, content, !seeded, bounds, innerCut);
        spaceWidth_ = outerWidth;
        spaceHeight_ = outerHeight;
        const std::array<uint32_t, 4> area = local(content, bounds);
        if (effect == kUIMaterialGroup) {
          // the walk blurs a tinting material's capture before its recipe, any other's after
          if (tinted) {
            blurRegion(content, spare, area, sigma, false);
            recipe(layer, content.view, spare.view, area);
          } else {
            recipe(layer, content.view, spare.view, area);
            blurRegion(spare, content, area, sigma, false);
          }
        } else if (sigmaX > 0 && sigmaY > 0) {
          blurRegion(content, spare, area, sigmaX, sigmaY, false);
        }
        if (surface) {
          Layer backing = layers[group];
          backing.fields[kSource] = backing.fields[kSource + 1] = 0;
          backing.fields[kSource + 2] = content.width;
          backing.fields[kSource + 3] = content.height;
          quad(current, backing, content.view, target, false, 0, 0, outCut);
        } else if (effect == kMaskGroup) {
          // a mask not yet rastered keeps nothing
          if (masked && textures[mask]) {
            Op keep{content.view, false, false, {area[0], area[1], area[2], area[3]}, {}};
            keep.mask = true;
            quad(keep, layers[mask], textures[mask], content, false);
            ops_.push_back(std::move(keep));
            quad(current, layers[group], content.view, target, true, static_cast<double>(target.x) - content.x,
                 static_cast<double>(target.y) - content.y, outCut);
          }
        } else if (effect == kUIMaterialGroup) {
          quad(current, layers[group], spare.view, target, true, static_cast<double>(target.x) - spare.x,
               static_cast<double>(target.y) - spare.y, outCut);
        } else if (effect == kDisplacementGroup) {
          displacement(current, group, content.texture, target, scissor);
        } else if (recolors(effect)) {
          colorMatrix(current, group, content, spare, target.texture, target.view, scissor, bounds);
        } else {
          quad(current, groupQuad, content.view, target, true, static_cast<double>(target.x) - content.x,
               static_cast<double>(target.y) - content.y, outCut);
        }
        hold(content);
        if (spared) hold(spare);
      }
    }
    flush();
  }

  // a plain group's own rectangle, which its effect parameters can set apart from its layer's
  static Layer plainGroupQuad(const Layer& layer) {
    Layer out = layer;
    double* f = out.fields;
    if (!(f[kEffectParams + 2] > 0 && f[kEffectParams + 3] > 0)) return out;
    const double s = f[kScale], ax = f[kAnchorX], ay = f[kAnchorY];
    const double lx = f[kEffectParams] * s + ax - s * ax, ly = f[kEffectParams + 1] * s + ay - s * ay;
    f[kMatrix + 12] += f[kMatrix] * lx + f[kMatrix + 4] * ly;
    f[kMatrix + 13] += f[kMatrix + 1] * lx + f[kMatrix + 5] * ly;
    f[kAnchorX] = f[kAnchorY] = 0;
    f[kWidth] = f[kEffectParams + 2];
    f[kHeight] = f[kEffectParams + 3];
    return out;
  }

  struct Box {
    double scale[2], from[2], to[2];
  };
  // an upright layer's edges in surface pixels; false when it turns, mirrors or has perspective
  static bool upright(const Layer& layer, Box& out) {
    const double* f = layer.fields;
    const double* m = f + kMatrix;
    if (m[1] != 0.0 || m[4] != 0.0 || m[3] != 0.0 || m[7] != 0.0 || m[15] != 1.0) return false;
    for (int axis = 0; axis < 2; ++axis) {
      const double base = m[axis * 5], anchor = f[kAnchorX + axis];
      const double scale = base * f[kScale];
      if (!(scale > 0.0)) return false;
      out.scale[axis] = scale;
      out.from[axis] = m[12 + axis] + base * anchor - scale * anchor + f[kTranslateX + axis];
      out.to[axis] = out.from[axis] + scale * f[kWidth + axis];
    }
    return true;
  }

  static bool shadowed(const Layer& layer) {
    return layer.fields[kShadowSigma] > 0 || layer.fields[kShadowColor + 3] > 0;
  }

  // a square cornered group around one backing is that backing at both opacities, trimmed to the
  // group. where an edge of each falls in the same pixel their coverages multiply, so the group
  // keeps its offscreen
  static bool foldPlainGroup(const Layer& group, Layer& only) {
    const auto square = [](const double* f) {
      return f[kRadius] == 0.0 && f[kCornerRadii] == 0.0 && f[kCornerRadii + 1] == 0.0 && f[kCornerRadii + 2] == 0.0;
    };
    double* f = only.fields;
    Box outer, inner;
    if (!square(group.fields) || shadowed(only) || !upright(group, outer) || !upright(only, inner)) return false;
    double from[2], to[2];
    bool trimmed = false;
    for (int axis = 0; axis < 2; ++axis) {
      const auto whole = [](double edge) { return std::fabs(edge - std::round(edge)) < 1e-3; };
      const double before = outer.from[axis] - inner.from[axis], after = inner.to[axis] - outer.to[axis];
      if ((std::fabs(before) < 1.0 && !whole(outer.from[axis])) || (std::fabs(after) < 1.0 && !whole(outer.to[axis])))
        return false;
      from[axis] = std::max(inner.from[axis], outer.from[axis]);
      to[axis] = std::min(inner.to[axis], outer.to[axis]);
      trimmed = trimmed || before > 0.0 || after > 0.0;
    }
    f[kOpacity] *= to[0] > from[0] && to[1] > from[1] ? group.fields[kOpacity] : 0.0;
    if (!trimmed || f[kOpacity] <= 0.0) return true;
    if (!square(f) || f[kBackingSeam] != 0.0) return false;
    for (int axis = 0; axis < 2; ++axis) {
      const double size = f[kWidth + axis], perPixel = f[kSource + 2 + axis] / size;
      const double kept = (to[axis] - from[axis]) / inner.scale[axis];
      f[kSource + axis] += (from[axis] - inner.from[axis]) / inner.scale[axis] * perPixel;
      f[kSource + 2 + axis] = kept * perPixel;
      f[kWidth + axis] = kept;
      f[kMatrix + axis * 5] = inner.scale[axis];
      f[kMatrix + 12 + axis] = from[axis];
      f[kTranslateX + axis] = f[kAnchorX + axis] = 0.0;
    }
    f[kScale] = 1.0;
    return true;
  }

  // `scissor` (surface pixels: left, top, width, height) within `target`, in its pixels
  static std::array<uint32_t, 4> local(const Target& target, const std::array<uint32_t, 4>& scissor) {
    const uint32_t l = std::clamp(scissor[0], target.x, target.x + target.width);
    const uint32_t t = std::clamp(scissor[1], target.y, target.y + target.height);
    const uint32_t r = std::clamp(scissor[0] + scissor[2], l, target.x + target.width);
    const uint32_t b = std::clamp(scissor[1] + scissor[3], t, target.y + target.height);
    return {l - target.x, t - target.y, r - l, b - t};
  }

  // whether a material samples only its own crop of what is under it
  bool readsCrop(const Layer& layer) const {
    const auto found = materials_->find(static_cast<uint32_t>(layer.fields[kTexture]));
    return found != materials_->end() && !found->second->capture && !found->second->variable.empty() &&
           found->second->variable[kVariableGroup] == 0;
  }

  // `bounds` (left, top, width, height) and what the variable blurs in `group` sample
  std::array<uint32_t, 4> withCrops(size_t group, const std::array<uint32_t, 4>& bounds) {
    if (whole_[group]) return bounds;
    int all[4] = {static_cast<int>(bounds[0]), static_cast<int>(bounds[1]),
                  static_cast<int>(bounds[0] + bounds[2]), static_cast<int>(bounds[1] + bounds[3])};
    int depth = 1;
    for (size_t at = group + 1; at < layers_->size() && depth > 0; ++at) {
      const Layer& layer = (*layers_)[at];
      const double kind = layer.fields[kKind];
      if (kind == kGroupLayer) ++depth;
      else if (kind == kGroupEnd) --depth;
      else if (kind == kMaterialLayer && layer.fields[kOpacity] > 0 && readsCrop(layer)) {
        double affine[6], clip[4];
        int crop[4];
        placement(layer, bounds, affine, clip);
        if (glass_.crop(*materials_->find(static_cast<uint32_t>(layer.fields[kTexture]))->second, layer.fields,
                        affine, spaceWidth_, spaceHeight_, crop))
          grow(all, crop);
      }
    }
    return {static_cast<uint32_t>(all[0]), static_cast<uint32_t>(all[1]),
            static_cast<uint32_t>(all[2] - all[0]), static_cast<uint32_t>(all[3] - all[1])};
  }

  // an idle offscreen of at least `w` by `h` pixels, or a new one
  Target pooled(uint32_t w, uint32_t h) {
    const uint32_t width = spaceWidth_, height = spaceHeight_;
    const auto bucket = [](uint32_t size, uint32_t limit) {
      return std::min(limit, (std::max(1u, size) + kPoolBucket - 1) / kPoolBucket * kPoolBucket);
    };
    w = bucket(w, width);
    h = bucket(h, height);
    // a moving or scaling group exposes different sizes across frames; grow geometrically.
    const uint32_t grownW = w > kPoolBucket ? std::min(width, std::bit_ceil(w)) : w;
    const uint32_t grownH = h > kPoolBucket ? std::min(height, std::bit_ceil(h)) : h;
    const uint64_t most = 4ull * grownW * grownH;
    // reuse an idle offscreen that fits inside the surface so scaling cards do not accumulate one
    // texture per intermediate bucket, but not one whose clear and store dwarf what it holds.
    Pooled* best = nullptr;
    uint64_t bestArea = UINT64_MAX;
    for (Pooled& pooled : pool_) {
      if (pooled.busy || pooled.width < w || pooled.height < h ||
          pooled.width > width || pooled.height > height)
        continue;
      const uint64_t area = static_cast<uint64_t>(pooled.width) * pooled.height;
      if (area <= most && area < bestArea) {
        best = &pooled;
        bestArea = area;
        if (pooled.width == w && pooled.height == h) break;
      }
    }
    if (!best) return take(grownW, grownH, 0, 0);
    best->busy = best->used = true;
    return {best->offscreen.texture, best->offscreen.view, 0, 0, best->width, best->height};
  }

  // a group's offscreen: its bounds with a cleared margin the blur and the linear filter read as
  // they would in the surface-sized offscreen, placed flush with a surface edge it reaches so a
  // clamped read there matches too; the surface's size where the group needs it whole
  Target acquire(size_t group, const std::array<uint32_t, 4>& bounds, double sigma) {
    const uint32_t width = spaceWidth_, height = spaceHeight_;
    if (whole_[group]) return take(width, height, 0, 0);
    const double pad = std::ceil(3 * sigma) + 2;
    const double l = std::max(0.0, bounds[0] - pad), t = std::max(0.0, bounds[1] - pad);
    const double r = std::min<double>(width, bounds[0] + bounds[2] + pad);
    const double b = std::min<double>(height, bounds[1] + bounds[3] + pad);
    Target out = pooled(static_cast<uint32_t>(r - l), static_cast<uint32_t>(b - t));
    out.x = std::min(static_cast<uint32_t>(l), width - out.width);
    out.y = std::min(static_cast<uint32_t>(t), height - out.height);
    return out;
  }

  Target take(uint32_t w, uint32_t h, uint32_t x, uint32_t y) {
    for (Pooled& pooled : pool_)
      if (!pooled.busy && pooled.width == w && pooled.height == h) {
        pooled.busy = pooled.used = true;
        return {pooled.offscreen.texture, pooled.offscreen.view, x, y, w, h};
      }
    pool_.push_back({createOffscreen(w, h), w, h, true, true, 0});
    const Offscreen& made = pool_.back().offscreen;
    return {made.texture, made.view, x, y, w, h};
  }

  void release(const Target& target) {
    for (Pooled& pooled : pool_)
      if (pooled.offscreen.texture == target.texture) pooled.busy = false;
  }

  // a group's offscreen stays out of the pool while the pass that draws it can still move down
  // past later groups (mergePasses), up to a surface of pixels and the small groups inside it
  void hold(const Target& target) {
    held_.push_back(target.texture);
    heldPixels_ += static_cast<uint64_t>(target.width) * target.height;
    if (4 * heldPixels_ > 5ull * offscreenWidth_ * offscreenHeight_) releaseHeld();
  }

  void releaseHeld() {
    for (Pooled& pooled : pool_)
      if (std::find(held_.begin(), held_.end(), pooled.offscreen.texture) != held_.end()) pooled.busy = false;
    held_.clear();
    heldPixels_ = 0;
  }

  // whether kCopyShader draws the quad: square, upright and uncut, each edge on a pixel, on a seam
  // or off the target. a screen read's source becomes the pixels under it
  static bool copies(QuadUniforms& u, const double* clip, const Target& target) {
    if (u.cutRect[2] > 0 || u.radii[0] != 0 || u.radii[1] != 0 || u.radii[2] != 0 || u.radii[3] != 0 ||
        clip[1] != 0 || clip[3] != 0 || clip[4] != 0 || clip[7] != 0 || clip[15] != 1 ||
        !(clip[0] > 0) || !(clip[5] < 0))
      return false;
    const double left = (clip[12] + 1) / 2 * target.width, top = (1 - clip[13]) / 2 * target.height;
    const double width = clip[0] * u.size[0] / 2 * target.width;
    const double height = -clip[5] * u.size[1] / 2 * target.height;
    const int seam = static_cast<int>(u.seam + 0.5);
    const auto whole = [](double v) { return std::fabs(v - std::round(v)) < 1.0 / 1024; };
    if (!((seam & 1) || left <= 0 || whole(left)) || !((seam & 4) || top <= 0 || whole(top)) ||
        !((seam & 2) || left + width >= target.width || whole(left + width)) ||
        !((seam & 8) || top + height >= target.height || whole(top + height)))
      return false;
    if (u.screen > 0) {
      u.source[0] = static_cast<float>(left + u.shift[0]);
      u.source[1] = static_cast<float>(top + u.shift[1]);
      u.source[2] = static_cast<float>(width);
      u.source[3] = static_cast<float>(height);
    }
    return true;
  }

  // one quad, its shadow first, sampling `texture` in its source rectangle or, for a group,
  // where the fragment lands
  // into `target`; a screen read samples where the fragment lands, `shiftX` and `shiftY` from
  // the target's pixels to the texture's
  void quad(Op& op, const Layer& layer, WGPUTextureView texture, const Target& target, bool screen,
            double shiftX = 0, double shiftY = 0, const Cut& cut = {}) {
    const double* f = layer.fields;
    if (f[kOpacity] <= 0 && f[kShadowSigma] <= 0 && f[kShadowColor + 3] <= 0) return;
    QuadUniforms u = {};
    for (int k = 0; k < 4; k++) {
      u.cutRect[k] = cut.rect[k];
      u.cutRadii[k] = cut.radii[k];
    }
    double clip[16];
    layerToClip(layer, target.width, target.height, clip, target.x, target.y);
    for (int k = 0; k < 16; k++) u.matrix[k] = static_cast<float>(clip[k]);
    for (int k = 0; k < 4; k++) u.source[k] = static_cast<float>(f[kSource + k]);
    u.size[0] = static_cast<float>(f[kWidth]);
    u.size[1] = static_cast<float>(f[kHeight]);
    u.radii[0] = static_cast<float>(f[kRadius]);
    for (int k = 0; k < 3; k++) u.radii[k + 1] = static_cast<float>(f[kCornerRadii + k]);
    u.continuous = static_cast<float>(f[kContinuous]);
    u.opacity = static_cast<float>(f[kOpacity]);
    u.sigma = static_cast<float>(f[kShadowSigma]);
    u.screen = screen ? 1 : 0;
    u.seam = f[kKind] == kBackingLayer && !screen ? static_cast<float>(f[kBackingSeam]) : 0.0f;
    u.shift[0] = static_cast<float>(shiftX);
    u.shift[1] = static_cast<float>(shiftY);
    u.offset[0] = static_cast<float>(f[kShadowX]);
    u.offset[1] = static_cast<float>(f[kShadowY]);
    for (int k = 0; k < 4; k++) u.color[k] = static_cast<float>(f[kShadowColor + k]);
    if (f[kShadowSigma] > 0 || f[kShadowColor + 3] > 0) {
      u.shadow = 1;
      op.draws.push_back({stage(&u, sizeof(u)), texture, nullptr,
                          {op.scissor[0], op.scissor[1], op.scissor[2], op.scissor[3]}, true});
      u.shadow = 0;
    }
    WGPUTextureView ink = nullptr;
    if (f[kKind] == kBackingLayer && f[kInkMaterial] > 0) {
      const auto row = inkRows_.find(static_cast<uint32_t>(f[kInkMaterial]));
      if (row != inkRows_.end() && row->second != SIZE_MAX) {
        const auto& m = materialOps_[row->second];
        const auto& a = m.affine;
        const auto& crop = m.ink;
        const auto& v = m.material->values;
        u.inkPoint[0] = (a[0] * f[kInkPoint] + a[1] * f[kInkPoint + 1] + a[2] - crop.x) / crop.width;
        u.inkPoint[1] = (a[3] * f[kInkPoint] + a[4] * f[kInkPoint + 1] + a[5] - crop.y) / crop.height;
        u.inkPoint[2] = 1;
        const int transfer = v[1] == 0 ? 0 : 3;
        for (int i = 0; i < 3; ++i)
          u.inkTransfer[i] = v[peach_glass_input::kUIKitInkFields[transfer + i]];
        ink = crop.view;
      }
    }
    const bool copy = !ink && copies(u, clip, target);
    op.draws.push_back({stage(&u, sizeof(u)), texture, ink,
                        {op.scissor[0], op.scissor[1], op.scissor[2], op.scissor[3]}, true, copy});
    if (!backdropTrackers_.empty()) {
      auto tracker = backdropTrackers_.find(target.texture);
      if (tracker != backdropTrackers_.end() && !tracker->second.dirtyAll) {
        const double margin = (f[kShadowSigma] > 0 || f[kShadowColor + 3] > 0)
            ? 3.0 * f[kShadowSigma] + std::max(std::fabs(f[kShadowX]), std::fabs(f[kShadowY])) + 2.0
            : 1.0;
        double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
        bool valid = true;
        for (int corner = 0; corner < 4; corner++) {
          const double x = (corner & 1) * f[kWidth], y = (corner >> 1) * f[kHeight];
          const double w = clip[3] * x + clip[7] * y + clip[15];
          if (!(w > 1e-6)) { valid = false; break; }
          const double px = (clip[0] * x + clip[4] * y + clip[12]) / w;
          const double py = (clip[1] * x + clip[5] * y + clip[13]) / w;
          const double sx = (px + 1.0) * 0.5 * target.width;
          const double sy = (1.0 - py) * 0.5 * target.height;
          left = std::min(left, sx);
          right = std::max(right, sx);
          top = std::min(top, sy);
          bottom = std::max(bottom, sy);
        }
        if (!valid) {
          tracker->second.dirtyAll = true;
        } else {
          const int sl = static_cast<int>(op.scissor[0]), st = static_cast<int>(op.scissor[1]);
          const int sr = static_cast<int>(op.scissor[0] + op.scissor[2]);
          const int sb = static_cast<int>(op.scissor[1] + op.scissor[3]);
          const int rect[4] = {
              std::max(sl, static_cast<int>(std::floor(left - margin))),
              std::max(st, static_cast<int>(std::floor(top - margin))),
              std::min(sr, static_cast<int>(std::ceil(right + margin))),
              std::min(sb, static_cast<int>(std::ceil(bottom + margin))),
          };
          markTargetDirty(target.texture, rect);
        }
      }
    }
  }

  void markTargetDirty(WGPUTexture texture, const int rect[4]) {
    if (backdropTrackers_.empty() || rect[2] <= rect[0] || rect[3] <= rect[1]) return;
    auto it = backdropTrackers_.find(texture);
    if (it == backdropTrackers_.end() || it->second.dirtyAll) return;
    if (it->second.dirty.size() >= 32) {
      int merged[4] = {rect[0], rect[1], rect[2], rect[3]};
      for (const auto& r : it->second.dirty) grow(merged, r.data());
      it->second.dirty.assign(1, {merged[0], merged[1], merged[2], merged[3]});
      return;
    }
    it->second.dirty.push_back({rect[0], rect[1], rect[2], rect[3]});
  }

  void markTargetDirtyAll(WGPUTexture texture) {
    if (backdropTrackers_.empty()) return;
    auto it = backdropTrackers_.find(texture);
    if (it != backdropTrackers_.end()) it->second.dirtyAll = true;
  }

  // `rect` (left, top, right, bottom) grows `region` to cover it
  static void grow(int* region, const int* rect) {
    if (rect[2] <= rect[0] || rect[3] <= rect[1]) return;
    if (region[2] <= region[0] || region[3] <= region[1]) {
      std::copy(rect, rect + 4, region);
      return;
    }
    region[0] = std::min(region[0], rect[0]);
    region[1] = std::min(region[1], rect[1]);
    region[2] = std::max(region[2], rect[2]);
    region[3] = std::max(region[3], rect[3]);
  }

  // a reader samples `rect` of the texture seed `seed` fills
  void sample(int seed, const std::array<int, 4>& rect) {
    if (seed >= 0) grow(seeds_[seed].region, rect.data());
  }

  // each seed copies what its readers sample, its captures' reads included, and an inner seed's
  // copy is a read of the texture it copies from; inner seeds come later, so they settle first
  void bound() {
    for (size_t i = seeds_.size(); i-- > 0;) {
      Seed& seed = seeds_[i];
      for (size_t capture : seed.captures) grow(seed.region, materialOps_[capture].reads);
      const int w = static_cast<int>(seed.width), h = static_cast<int>(seed.height);
      int* r = seed.region;
      if (seed.whole) {
        r[0] = r[1] = 0;
        r[2] = w;
        r[3] = h;
      }
      const int right = std::clamp(static_cast<int>(seed.fromWidth) - seed.fromX, 0, w);
      const int bottom = std::clamp(static_cast<int>(seed.fromHeight) - seed.fromY, 0, h);
      r[0] = std::clamp(r[0], std::clamp(-seed.fromX, 0, right), right);
      r[1] = std::clamp(r[1], std::clamp(-seed.fromY, 0, bottom), bottom);
      r[2] = std::clamp(r[2], r[0], right);
      r[3] = std::clamp(r[3], r[1], bottom);
      uint32_t* scissor = ops_[seed.op].scissor;
      scissor[0] = r[0];
      scissor[1] = r[1];
      scissor[2] = r[2] - r[0];
      scissor[3] = r[3] - r[1];
      if (seed.parent < 0) continue;
      if (seed.whole) seeds_[seed.parent].whole = true;
      else if (r[2] > r[0] && r[3] > r[1])
        sample(seed.parent, {r[0] + seed.fromX, r[1] + seed.fromY, r[2] + seed.fromX, r[3] + seed.fromY});
    }
  }

  // a material row: what is drawn so far, then its glass over what its target reads, then, below
  // full opacity, the glass's scratch layer at its opacity as the walk's seeded material layer
  // composites
  void material(Op& current, size_t row, const Target& into, const std::array<uint32_t, 4>& scissor,
                const Cut& cut = {}) {
    const WGPUTexture texture = into.texture;
    const WGPUTextureView target = into.view;
    const Layer& layer = (*layers_)[row];
    const auto found = materials_->find(static_cast<uint32_t>(layer.fields[kTexture]));
    if (found == materials_->end() || layer.fields[kOpacity] <= 0) return;
    // the rows under it and the backings they draw; build walks rows in ascending order
    for (; prefixHashed_ < row; ++prefixHashed_) {
      const auto* bytes = reinterpret_cast<const uint8_t*>((*layers_)[prefixHashed_].fields);
      constexpr size_t fieldBytes = sizeof((*layers_)[prefixHashed_].fields);
      for (size_t offset = 0; offset + sizeof(uint64_t) <= fieldBytes; offset += sizeof(uint64_t)) {
        uint64_t word = 0;
        std::memcpy(&word, bytes + offset, sizeof(word));
        prefixHash_ = (prefixHash_ ^ word) * 1099511628211ull;
      }
      const uint64_t textureWord = static_cast<uint64_t>(reinterpret_cast<uintptr_t>((*textures_)[prefixHashed_]));
      prefixHash_ = (prefixHash_ ^ textureWord) * 1099511628211ull;
    }
    const uint64_t generation = prefixHash_;
    MaterialOp m{row, materialOps_.size(), 0, generation, found->second.get(), texture,
                 into.reads ? into.reads : root_, into.reads ? into.readsTexture : rootTexture_,
                 spaceWidth_, spaceHeight_, {}, {},
                 layer.fields[kOpacity] < 1, {}};
    m.into = {texture, target, into.width, into.height, static_cast<int>(into.x), static_cast<int>(into.y)};
    m.underX = static_cast<int>(into.readsX);
    m.underY = static_cast<int>(into.readsY);
    const std::array<uint32_t, 4> own = local(into, scissor);
    if (m.material->capture) {
      // a capture draws nothing: it keeps what is under it where the ops reach it
      m.layered = false;
      captureRows_[static_cast<uint32_t>(layer.fields[kMaterialId])] = m.ordinal;
      if (into.readsSeed >= 0) seeds_[into.readsSeed].captures.push_back(m.ordinal);
      Op capture{target, false, false, {own[0], own[1], own[2], own[3]}, {}};
      capture.material = static_cast<int>(m.ordinal);
      materialOps_.push_back(m);
      ops_.push_back(std::move(current));
      ops_.push_back(std::move(capture));
      current = Op{target, false, false, {own[0], own[1], own[2], own[3]}, {}};
      return;
    }
    placement(layer, scissor, m.affine, m.clip);
    double halo = 0;
    int depth = 0;
    if (!glass_.area(*m.material, layer.fields, m.affine, m.clip, m.width, m.height, m.area, halo, depth))
      return;
    if (cut.active() && m.area[2] > cut.rect[0] && m.area[0] < cut.rect[0] + cut.rect[2] &&
        m.area[3] > cut.rect[1] && m.area[1] < cut.rect[1] + cut.rect[3]) {
      m.layered = true;
    }
    // share one blur pyramid across non-overlapping uikit glasses over the same
    // underTexture whenever nothing drawn since that pyramid's capture enters this glass's support
    if (m.material->variable.empty()) {
      auto& tracker = backdropTrackers_[m.underTexture];
      bool canReuse = tracker.slot < backdropExtents_.size() && tracker.generation != 0 && !tracker.dirtyAll;
      if (canReuse) {
        const double rl = m.area[0] - halo, rt = m.area[1] - halo;
        const double rr = m.area[2] + halo, rb = m.area[3] + halo;
        for (const auto& d : tracker.dirty) {
          if (d[0] < rr && d[2] > rl && d[1] < rb && d[3] > rt) {
            canReuse = false;
            break;
          }
        }
      }
      if (canReuse) {
        m.backdropSlot = tracker.slot;
        m.generation = tracker.generation;
      } else {
        m.backdropSlot = backdropExtents_.size();
        m.generation = generation;
        tracker.slot = m.backdropSlot;
        tracker.generation = m.generation;
        tracker.dirtyAll = false;
        tracker.dirty.clear();
        backdropExtents_.emplace_back();
      }
      auto& extent = backdropExtents_[m.backdropSlot];
      extent.depth = std::max(extent.depth, depth);
      extent.right = std::max(extent.right, m.area[2] + halo);
      extent.bottom = std::max(extent.bottom, m.area[3] + halo);
    }
    markTargetDirty(m.target, m.area);
    // what it samples: a variable blur its crop of its own target's reads or of its group's
    // capture, other glass the capture's whole pyramid; and the target where it draws, which its
    // layers and ink copy
    sample(into.seed, {m.area[0] - m.into.x, m.area[1] - m.into.y, m.area[2] - m.into.x, m.area[3] - m.into.y});
    if (m.material->variable.empty()) {
      if (into.readsSeed >= 0) seeds_[into.readsSeed].whole = true;
    } else if (const double group = m.material->variable[kVariableGroup]; group != 0) {
      const auto captured = captureRows_.find(static_cast<uint32_t>(group));
      int crop[4];
      if (captured != captureRows_.end()) {
        MaterialOp& capture = materialOps_[captured->second];
        if (glass_.crop(*m.material, layer.fields, m.affine, capture.width, capture.height, crop)) grow(capture.reads, crop);
      }
    } else if (int crop[4]; glass_.crop(*m.material, layer.fields, m.affine, m.width, m.height, crop)) {
      sample(into.readsSeed, {crop[0] - m.underX, crop[1] - m.underY, crop[2] - m.underX, crop[3] - m.underY});
    }
    const auto ink = inkRows_.find(found->first);
    if (ink != inkRows_.end() && m.material->values[peach_glass_input::kUIKitHasInk] == 1) {
      m.ink = take(m.area[2] - m.area[0], m.area[3] - m.area[1], m.area[0], m.area[1]);
      ink->second = m.ordinal;
    }
    const uint32_t drawnW = m.area[2] - m.area[0], drawnH = m.area[3] - m.area[1];
    if (m.layered || (4ull * drawnW * drawnH <= static_cast<uint64_t>(into.width) * into.height &&
                      (procs_.textureGetUsage(texture) & WGPUTextureUsage_CopyDst)))
      m.scratch = pooled(drawnW, drawnH);
    Op glass{target, false, false, {own[0], own[1], own[2], own[3]}, {}};
    glass.material = static_cast<int>(m.ordinal);
    materialOps_.push_back(m);
    ops_.push_back(std::move(current));
    ops_.push_back(std::move(glass));
    current = Op{target, false, false, {own[0], own[1], own[2], own[3]}, {}};
    if (m.scratch.texture) hold(m.scratch);
    if (!m.layered) return;
    // the scratch where the glass drew, at its opacity
    const int* area = m.area;
    Layer over;
    over.fields[kOpacity] = layer.fields[kOpacity];
    over.fields[kScale] = 1;
    for (int k = 0; k < 4; k++) over.fields[kMatrix + k * 5] = 1;
    over.fields[kMatrix + 12] = area[0];
    over.fields[kMatrix + 13] = area[1];
    over.fields[kWidth] = area[2] - area[0];
    over.fields[kHeight] = area[3] - area[1];
    quad(current, over, m.scratch.view, into, true, m.into.x - area[0], m.into.y - area[1], cut);
  }

  // a color matrix group: what is drawn so far, the group's coverage through its shape and opacity
  // into its spare offscreen, then what is under it recolored where that coverage falls
  void colorMatrix(Op& current, size_t row, const Target& content, const Target& spare,
                   WGPUTexture texture, WGPUTextureView target, const std::array<uint32_t, 4>& scissor,
                   const std::array<uint32_t, 4>& bounds) {
    const uint32_t rl = std::max(bounds[0], scissor[0]), rt = std::max(bounds[1], scissor[1]);
    const uint32_t rr = std::min(bounds[0] + bounds[2], scissor[0] + scissor[2]);
    const uint32_t rb = std::min(bounds[1] + bounds[3], scissor[1] + scissor[3]);
    if (rr <= rl || rb <= rt) return;
    const int dirtyRect[4] = {static_cast<int>(rl), static_cast<int>(rt),
                              static_cast<int>(rr), static_cast<int>(rb)};
    markTargetDirty(texture, dirtyRect);
    const Layer& layer = (*layers_)[row];
    ops_.push_back(std::move(current));
    const auto area = local(spare, bounds);
    Op mask{spare.view, true, false, {area[0], area[1], area[2], area[3]}, {}};
    quad(mask, layer, content.view, spare, true);
    ops_.push_back(std::move(mask));
    MatrixUniforms uniforms{};
    uniforms[20] = spare.x;
    uniforms[21] = spare.y;
    std::array<uint32_t, 4> strip{};
    if (layer.fields[kTexture] == kPlusVibrancyGroup) {
      for (int c = 0; c < 3; c++) {
        uniforms[c * 5] = 1;
        uniforms[c * 4 + 3] = static_cast<float>(layer.fields[kRecolor + c]) - 1;
        uniforms[12 + c] = static_cast<float>(layer.fields[kRecolor + 3 + c]);
      }
      uniforms[15] = static_cast<float>(layer.fields[kRecolor + 6]);
      uniforms[19] = 1;
      if (uniforms[15] > 0 && uniforms[15] < 1) {
        const auto box = groupBounds(layer, 0);
        const uint32_t pad = (box[3] * 5 + 3) / 4;
        const uint32_t top = box[1] - std::min(box[1], pad);
        const uint32_t bottom = std::min(spaceHeight_, box[1] + box[3] + pad);
        const uint32_t left = std::min(rl, box[0]), start = std::min(rt, top);
        strip = {left, start, std::max(rr, box[0] + box[2]) - left, std::max(rb, bottom) - start};
        uniforms[16] = box[0] + box[2] * 0.5f;
        uniforms[17] = (top + bottom) * 0.5f;
        uniforms[18] = std::max(box[2], 1u);
        uniforms[19] = bottom - top;
      }
    } else {
      for (int k = 0; k < 12; k++) uniforms[k] = static_cast<float>(layer.fields[kRecolor + k]);
      uniforms[15] = -1;
      for (int k = 0; k < 4; k++) uniforms[16 + k] = static_cast<float>(layer.fields[kEffectParams + k]);
    }
    Op recolor{target, false, false, {rl, rt, rr - rl, rb - rt}, {}};
    recolor.colorMatrix = static_cast<int>(colorMatrixOps_.size());
    colorMatrixOps_.push_back({texture, spare.view, stage(uniforms, sizeof(uniforms)), nullptr, strip});
    ops_.push_back(std::move(recolor));
    current = Op{target, false, false, {scissor[0], scissor[1], scissor[2], scissor[3]}, {}};
  }

  static constexpr WGPUBlendState kSourceOver{
      {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha},
      {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha}};
  static constexpr WGPUBlendState kKeepByAlpha{
      {WGPUBlendOperation_Add, WGPUBlendFactor_Zero, WGPUBlendFactor_SrcAlpha},
      {WGPUBlendOperation_Add, WGPUBlendFactor_Zero, WGPUBlendFactor_SrcAlpha}};

  struct SharedCache {
    Procs procs;
    WGPUDevice device;
    WGPUTextureFormat format;
    std::mutex mu;
    WGPUBindGroupLayout layout = nullptr;
    WGPUSampler sampler = nullptr;
    WGPUBindGroupLayout matrixLayout = nullptr;
    std::array<WGPURenderPipeline, kQuadKinds> quadPipelines{};
    std::array<bool, kQuadKinds> quadRequested{};
    WGPURenderPipeline colorMatrixPipeline = nullptr;
    bool colorMatrixRequested = false;

    SharedCache(const Procs& procs, WGPUDevice device, WGPUTextureFormat format)
        : procs(procs), device(device), format(format) {
      procs.deviceAddRef(device);
    }
    ~SharedCache() {
      if (colorMatrixPipeline) procs.renderPipelineRelease(colorMatrixPipeline);
      if (matrixLayout) procs.bindGroupLayoutRelease(matrixLayout);
      for (auto pipeline : quadPipelines) {
        if (pipeline) procs.renderPipelineRelease(pipeline);
      }
      if (sampler) procs.samplerRelease(sampler);
      if (layout) procs.bindGroupLayoutRelease(layout);
      procs.deviceRelease(device);
    }
  };

  struct CacheKey {
    WGPUDevice device;
    WGPUTextureFormat format;
    bool operator==(const CacheKey&) const = default;
  };
  struct CacheKeyHash {
    size_t operator()(const CacheKey& k) const noexcept {
      return std::hash<uintptr_t>{}(reinterpret_cast<uintptr_t>(k.device)) ^
             (static_cast<size_t>(k.format) * 0x9e3779b97f4a7c15ULL);
    }
  };

  static std::shared_ptr<SharedCache> sharedFor(const Procs& procs, WGPUDevice device,
                                                WGPUTextureFormat format) {
    static std::mutex mu;
    static std::unordered_map<CacheKey, std::weak_ptr<SharedCache>, CacheKeyHash> byKey;
    std::lock_guard<std::mutex> lock(mu);
    const CacheKey key{device, format};
    if (auto it = byKey.find(key); it != byKey.end()) {
      if (auto existing = it->second.lock()) return existing;
    }
    auto created = std::make_shared<SharedCache>(procs, device, format);
    byKey[key] = created;
    return created;
  }

  template <class Make>
  void describePipeline(WGPUBindGroupLayout layout, const char* shader,
                        WGPUPrimitiveTopology topology, const WGPUBlendState* blend, Make make) {
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = {shader, WGPU_STRLEN};
    WGPUShaderModuleDescriptor moduleDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    moduleDesc.nextInChain = &wgsl.chain;
    const auto module = procs_.deviceCreateShaderModule(device_, &moduleDesc);
    WGPUPipelineLayoutDescriptor layoutDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    layoutDesc.bindGroupLayoutCount = 1;
    layoutDesc.bindGroupLayouts = &layout;
    const auto pipelineLayout = procs_.deviceCreatePipelineLayout(device_, &layoutDesc);

    WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
    color.format = format_;
    color.blend = blend;
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = {"fragmentMain", WGPU_STRLEN};
    fragment.targetCount = 1;
    fragment.targets = &color;
    WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    desc.label = {"peach-frame", WGPU_STRLEN};
    desc.layout = pipelineLayout;
    desc.vertex.module = module;
    desc.vertex.entryPoint = {"vertexMain", WGPU_STRLEN};
    desc.primitive.topology = topology;
    desc.fragment = &fragment;
    make(desc);
    procs_.pipelineLayoutRelease(pipelineLayout);
    procs_.shaderModuleRelease(module);
  }

  WGPURenderPipeline makePipeline(WGPUBindGroupLayout layout, const char* shader,
                                  WGPUPrimitiveTopology topology = WGPUPrimitiveTopology_TriangleList,
                                  const WGPUBlendState* blend = nullptr) {
    WGPURenderPipeline pipeline = nullptr;
    describePipeline(layout, shader, topology, blend, [&](const WGPURenderPipelineDescriptor& desc) {
      pipeline = procs_.deviceCreateRenderPipeline(device_, &desc);
    });
    return pipeline;
  }

  void prepareQuadLayout() {
    if (cache_->layout) return;
    WGPUBindGroupLayoutEntry entries[4] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                                           WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                                           WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                                           WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    entries[0].buffer.type = WGPUBufferBindingType_Uniform;
    entries[0].buffer.hasDynamicOffset = true;
    entries[0].buffer.minBindingSize = sizeof(QuadUniforms);
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].texture.sampleType = WGPUTextureSampleType_Float;
    entries[1].texture.viewDimension = WGPUTextureViewDimension_2D;
    entries[2].binding = 2;
    entries[2].visibility = WGPUShaderStage_Fragment;
    entries[2].sampler.type = WGPUSamplerBindingType_Filtering;
    entries[3] = entries[1];
    entries[3].binding = 3;
    WGPUBindGroupLayoutDescriptor layoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    layoutDesc.entryCount = 4;
    layoutDesc.entries = entries;
    cache_->layout = procs_.deviceCreateBindGroupLayout(device_, &layoutDesc);

    WGPUSamplerDescriptor samplerDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    samplerDesc.magFilter = WGPUFilterMode_Linear;
    samplerDesc.minFilter = WGPUFilterMode_Linear;
    cache_->sampler = procs_.deviceCreateSampler(device_, &samplerDesc);
  }

  struct QuadProgram {
    const char* shader;
    WGPUPrimitiveTopology topology;
    const WGPUBlendState* blend;
  };
  static constexpr std::array<QuadProgram, kQuadKinds> kQuadPrograms{{
      {kFrameShader, WGPUPrimitiveTopology_TriangleStrip, &kSourceOver},
      {kFrameShader, WGPUPrimitiveTopology_TriangleStrip, &kKeepByAlpha},
      {kBlurShader, WGPUPrimitiveTopology_TriangleList, nullptr},
      {kMaterialShader, WGPUPrimitiveTopology_TriangleList, nullptr},
      {kCopyShader, WGPUPrimitiveTopology_TriangleStrip, &kSourceOver},
      {kCopyShader, WGPUPrimitiveTopology_TriangleStrip, nullptr},
  }};

  WGPURenderPipeline quadPipeline(QuadKind kind) {
    const size_t index = static_cast<size_t>(kind);
    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      if (cache_->quadPipelines[index]) return cache_->quadPipelines[index];
    }
    prepareQuadLayout();
    const auto& program = kQuadPrograms[index];
    WGPURenderPipeline made = makePipeline(cache_->layout, program.shader, program.topology, program.blend);
    std::lock_guard<std::mutex> lock(cache_->mu);
    if (!cache_->quadPipelines[index]) {
      cache_->quadPipelines[index] = made;
    } else if (made) {
      procs_.renderPipelineRelease(made);
    }
    return cache_->quadPipelines[index];
  }

  WGPURenderPipeline drawPipeline(const Op& op, const Draw& draw) {
    if (op.blur) return quadPipeline(QuadKind::blur);
    if (op.recipe) return quadPipeline(QuadKind::material);
    if (op.mask) return quadPipeline(QuadKind::mask);
    if (!draw.copy) return quadPipeline(QuadKind::plain);
    // perf: the first copy over transparent black saves a full screen blend.
    // a color matrix paints before the quads, even on a cleared pass.
    const bool first = op.clear && op.colorMatrix < 0 && &draw == op.draws.data();
    return quadPipeline(first ? QuadKind::firstCopy : QuadKind::copy);
  }

  void prepareColorMatrixLayout() {
    if (cache_->matrixLayout) return;
    WGPUBindGroupLayoutEntry matrixEntries[3] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                                                 WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                                                 WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT};
    matrixEntries[0].binding = 0;
    matrixEntries[0].visibility = WGPUShaderStage_Fragment;
    matrixEntries[0].buffer.type = WGPUBufferBindingType_Uniform;
    matrixEntries[0].buffer.hasDynamicOffset = true;
    matrixEntries[0].buffer.minBindingSize = sizeof(MatrixUniforms);
    for (int k = 1; k < 3; k++) {
      matrixEntries[k].binding = k;
      matrixEntries[k].visibility = WGPUShaderStage_Fragment;
      matrixEntries[k].texture.sampleType = WGPUTextureSampleType_UnfilterableFloat;
      matrixEntries[k].texture.viewDimension = WGPUTextureViewDimension_2D;
    }
    WGPUBindGroupLayoutDescriptor layoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    layoutDesc.entryCount = 3;
    layoutDesc.entries = matrixEntries;
    cache_->matrixLayout = procs_.deviceCreateBindGroupLayout(device_, &layoutDesc);
  }

  WGPURenderPipeline colorMatrixPipeline() {
    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      if (cache_->colorMatrixPipeline) return cache_->colorMatrixPipeline;
    }
    prepareColorMatrixLayout();
    WGPURenderPipeline made = makePipeline(cache_->matrixLayout, kColorMatrixShader);
    std::lock_guard<std::mutex> lock(cache_->mu);
    if (!cache_->colorMatrixPipeline) {
      cache_->colorMatrixPipeline = made;
    } else if (made) {
      procs_.renderPipelineRelease(made);
    }
    return cache_->colorMatrixPipeline;
  }

  struct PendingPipeline {
    std::weak_ptr<SharedCache> cache;
    Procs procs;
    int quadIndex;  // a QuadKind for quadPipelines, -1 for colorMatrixPipeline
  };

  void warmQuad(size_t i) {
    prepareQuadLayout();
    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      if (cache_->quadPipelines[i] || cache_->quadRequested[i]) return;
      cache_->quadRequested[i] = true;
    }
    const auto& program = kQuadPrograms[i];
    describePipeline(cache_->layout, program.shader, program.topology, program.blend,
                     [&](const WGPURenderPipelineDescriptor& desc) {
                       WGPUCreateRenderPipelineAsyncCallbackInfo cb =
                           WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
                       cb.mode = WGPUCallbackMode_AllowSpontaneous;
                       cb.callback = [](WGPUCreatePipelineAsyncStatus status,
                                        WGPURenderPipeline made, WGPUStringView, void* data,
                                        void*) {
                         std::unique_ptr<PendingPipeline> p(static_cast<PendingPipeline*>(data));
                         if (status != WGPUCreatePipelineAsyncStatus_Success) return;
                         if (auto c = p->cache.lock()) {
                           std::lock_guard<std::mutex> lock(c->mu);
                           auto& slot = c->quadPipelines[static_cast<size_t>(p->quadIndex)];
                           if (!slot) {
                             slot = made;
                             return;
                           }
                         }
                         p->procs.renderPipelineRelease(made);
                       };
                       cb.userdata1 = new PendingPipeline{cache_, procs_, static_cast<int>(i)};
                       procs_.deviceCreateRenderPipelineAsync(device_, &desc, cb);
                     });
  }

  void warmPipelines() {
    for (size_t i = 0; i < kQuadPrograms.size(); ++i) warmQuad(i);
    bool needMatrix = false;
    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      if (!cache_->colorMatrixPipeline && !cache_->colorMatrixRequested) {
        cache_->colorMatrixRequested = true;
        needMatrix = true;
      }
    }
    if (needMatrix) {
      prepareColorMatrixLayout();
      describePipeline(cache_->matrixLayout, kColorMatrixShader, WGPUPrimitiveTopology_TriangleList,
                       nullptr, [&](const WGPURenderPipelineDescriptor& desc) {
                         WGPUCreateRenderPipelineAsyncCallbackInfo cb =
                             WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
                         cb.mode = WGPUCallbackMode_AllowSpontaneous;
                         cb.callback = [](WGPUCreatePipelineAsyncStatus status,
                                          WGPURenderPipeline made, WGPUStringView, void* data,
                                          void*) {
                           std::unique_ptr<PendingPipeline> p(static_cast<PendingPipeline*>(data));
                           if (status != WGPUCreatePipelineAsyncStatus_Success) return;
                           if (auto c = p->cache.lock()) {
                             std::lock_guard<std::mutex> lock(c->mu);
                             if (!c->colorMatrixPipeline) {
                               c->colorMatrixPipeline = made;
                               return;
                             }
                           }
                           p->procs.renderPipelineRelease(made);
                         };
                         cb.userdata1 = new PendingPipeline{cache_, procs_, -1};
                         procs_.deviceCreateRenderPipelineAsync(device_, &desc, cb);
                       });
    }
  }

  // copies what is under a color matrix group out of its target, then recolors it in place
  WGPUBindGroup prepareRecolor(WGPUCommandEncoder encoder, const Op& op, const ColorMatrixOp& c) {
    WGPUTextureView underView = c.sourceView;
    if (!underView) {
      // a surface larger than the frame recolors past the frame's edge
      const auto* area = c.sourceRect[2] ? c.sourceRect.data() : op.scissor;
      const uint32_t needWidth = std::max(offscreenWidth_, area[0] + area[2]);
      const uint32_t needHeight = std::max(offscreenHeight_, area[1] + area[3]);
      if (under_.texture && (underWidth_ < needWidth || underHeight_ < needHeight)) {
        forget(under_.view);
        procs_.textureViewRelease(under_.view);
        glass_.retireTexture(under_.texture);
        under_ = {};
      }
      if (!under_.texture) {
        underWidth_ = needWidth;
        underHeight_ = needHeight;
        WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
        descriptor.size = {needWidth, needHeight, 1};
        descriptor.format = format_;
        descriptor.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
        under_.texture = procs_.deviceCreateTexture(device_, &descriptor);
        under_.view = procs_.textureCreateView(under_.texture, nullptr);
      }
      WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
      source.texture = c.target;
      source.origin = {area[0], area[1], 0};
      WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
      destination.texture = under_.texture;
      destination.origin = source.origin;
      WGPUExtent3D extent = {area[2], area[3], 1};
      procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
      underView = under_.view;
    }
    return matrixBindGroup(c.coverage, underView);
  }

  // a displacement group: what is drawn so far, then its content warped through the group's
  // union field
  void displacement(Op& current, size_t row, WGPUTexture content, const Target& target,
                    const std::array<uint32_t, 4>& scissor) {
    markTargetDirtyAll(target.texture);
    DisplacementOp d{row, content, target.width, target.height, {}, {}};
    placement((*layers_)[row], scissor, d.affine, d.clip);
    Op warp{target.view, false, false, {scissor[0], scissor[1], scissor[2], scissor[3]}, {}};
    warp.displacement = static_cast<int>(displacementOps_.size());
    displacementOps_.push_back(d);
    ops_.push_back(std::move(current));
    ops_.push_back(std::move(warp));
    current = Op{target.view, false, false, {scissor[0], scissor[1], scissor[2], scissor[3]}, {}};
  }

  // a layer's layer pixel to target pixel affine (a, b, tx, c, d, ty) and the scissor as left,
  // top, right, bottom
  static void placement(const Layer& layer, const std::array<uint32_t, 4>& scissor, double* affine, double* clip) {
    const double* f = layer.fields;
    const double s = f[kScale], ax = f[kAnchorX], ay = f[kAnchorY];
    const double local[16] = {s, 0, 0, 0, 0, s, 0, 0, 0, 0, 1, 0, ax - s * ax, ay - s * ay, 0, 1};
    double toTarget[16];
    multiply(f + kMatrix, local, toTarget);
    affine[0] = toTarget[0];
    affine[1] = toTarget[4];
    affine[2] = toTarget[12] + f[kTranslateX];
    affine[3] = toTarget[1];
    affine[4] = toTarget[5];
    affine[5] = toTarget[13] + f[kTranslateY];
    clip[0] = scissor[0];
    clip[1] = scissor[1];
    clip[2] = scissor[0] + scissor[2];
    clip[3] = scissor[1] + scissor[3];
  }

  void blur(WGPUTextureView from, WGPUTextureView to, float x, float y, double sigma,
            const std::array<uint32_t, 4>& bounds, bool normalize = false) {
    double taps = std::ceil(3 * sigma);
    if (normalize) {
      taps = -std::min(taps, static_cast<double>(x != 0 ? bounds[2] : bounds[3]));
    }
    const float uniforms[8] = {x, y, static_cast<float>(sigma), static_cast<float>(taps), 0, 0, 0, 0};
    ops_.push_back(Op{to, true, true, {bounds[0], bounds[1], bounds[2], bounds[3]},
                      {{stage(uniforms, sizeof(uniforms)), from}}});
  }

  void resample(WGPUTextureView from, WGPUTextureView to, const std::array<float, 4>& srcRect,
                const std::array<uint32_t, 4>& dstRect, bool downsample) {
    const std::array<float, 8> uniforms = downsample
        ? std::array<float, 8>{srcRect[0], srcRect[1], -1.0f, 0.0f, srcRect[2], srcRect[3],
                               1.0f / static_cast<float>(dstRect[2]),
                               1.0f / static_cast<float>(dstRect[3])}
        : std::array<float, 8>{0.0f, 0.0f, -2.0f, 0.0f,
                               static_cast<float>(dstRect[0]), static_cast<float>(dstRect[1]),
                               1.0f / static_cast<float>(dstRect[2]),
                               1.0f / static_cast<float>(dstRect[3])};
    ops_.push_back(Op{to, true, true, {dstRect[0], dstRect[1], dstRect[2], dstRect[3]},
                      {{stage(uniforms.data(), sizeof(uniforms)), from}}});
  }

  // downsample large blurs into a pyramid so wide retina blurs stay bounded in gpu taps. a blur of
  // few taps costs less than the pyramid's passes
  void blurRegion(const Target& src, const Target& scratch, const std::array<uint32_t, 4>& bounds,
                  double sigmaX, double sigmaY, bool normalize) {
    const uint32_t bw = bounds[2], bh = bounds[3];
    if (std::min(sigmaX, sigmaY) <= 4.0 || bw < 16 || bh < 16 ||
        3.0 * std::max(sigmaX, sigmaY) * bw * bh <= kDirectBlurTaps) {
      blur(src.view, scratch.view, 1, 0, sigmaX, bounds, normalize);
      blur(scratch.view, src.view, 0, 1, sigmaY, bounds, normalize);
      return;
    }
    std::vector<Target> levels;
    uint32_t curW = std::max<uint32_t>(4, (bw + 1) / 2);
    uint32_t curH = std::max<uint32_t>(4, (bh + 1) / 2);
    levels.push_back(take(curW, curH, 0, 0));
    resample(src.view, levels.back().view,
             {static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
              static_cast<float>(bw), static_cast<float>(bh)},
             {0, 0, curW, curH}, true);
    while (levels.size() < 4 && curW >= 16 && curH >= 16 &&
           sigmaX / (static_cast<double>(bw) / curW) > 4.0 &&
           sigmaY / (static_cast<double>(bh) / curH) > 4.0) {
      const uint32_t prevW = curW, prevH = curH;
      curW = std::max<uint32_t>(4, (curW + 1) / 2);
      curH = std::max<uint32_t>(4, (curH + 1) / 2);
      Target next = take(curW, curH, 0, 0);
      resample(levels.back().view, next.view,
               {0.0f, 0.0f, static_cast<float>(prevW), static_cast<float>(prevH)},
               {0, 0, curW, curH}, true);
      levels.push_back(next);
    }
    const double sx = sigmaX / (static_cast<double>(bw) / curW);
    const double sy = sigmaY / (static_cast<double>(bh) / curH);
    Target tmp = take(curW, curH, 0, 0);
    const std::array<uint32_t, 4> small{0, 0, curW, curH};
    blur(levels.back().view, tmp.view, 1, 0, sx, small, normalize);
    blur(tmp.view, levels.back().view, 0, 1, sy, small, normalize);
    release(tmp);
    resample(levels.back().view, src.view,
             {0.0f, 0.0f, static_cast<float>(curW), static_cast<float>(curH)},
             bounds, false);
    for (const Target& level : levels) release(level);
  }

  void blurRegion(const Target& src, const Target& scratch, const std::array<uint32_t, 4>& bounds,
                  double sigma, bool normalize) {
    blurRegion(src, scratch, bounds, sigma, sigma, normalize);
  }

  // a material group's recipe from `from` into `to` over `bounds`
  void recipe(const Layer& layer, WGPUTextureView from, WGPUTextureView to, const std::array<uint32_t, 4>& bounds) {
    const double* r = layer.fields + kRecolor;
    const float uniforms[12] = {
        static_cast<float>(r[0]), static_cast<float>(r[1]), static_cast<float>(r[2]),  static_cast<float>(r[3]),
        static_cast<float>(r[7]), static_cast<float>(r[8]), static_cast<float>(r[9]),  static_cast<float>(r[10]),
        static_cast<float>(r[4]), static_cast<float>(r[5]), static_cast<float>(r[6]), 0};
    Op pass{to, true, false, {bounds[0], bounds[1], bounds[2], bounds[3]}, {{stage(uniforms, sizeof(uniforms)), from}}};
    pass.recipe = true;
    ops_.push_back(std::move(pass));
  }

  uint32_t stage(const void* data, size_t size) {
    const uint32_t offset = static_cast<uint32_t>(staging_.size());
    staging_.resize(offset + kQuadStride, 0);
    std::memcpy(staging_.data() + offset, data, size);
    return offset;
  }

  bool computeClipDifferenceCut(const Layer& layer, const Target& target, Cut& out) const {
    const double* f = layer.fields;
    const double* m = f + kMatrix;
    const double s = f[kScale];
    if (m[1] != 0.0 || m[4] != 0.0 || m[3] != 0.0 || m[7] != 0.0 || m[15] != 1.0) return false;
    const double sx = m[0] * s, sy = m[5] * s;
    if (!(sx > 0.0 && sy > 0.0) || std::fabs(sx - sy) >= 1e-3) return false;
    const double ew = f[kEffectParams + 2], eh = f[kEffectParams + 3];
    if (!(ew > 0.0 && eh > 0.0)) return false;
    const double ax = f[kAnchorX], ay = f[kAnchorY];
    const double l = m[12] + m[0] * (ax - s * ax) + f[kTranslateX];
    const double t = m[13] + m[5] * (ay - s * ay) + f[kTranslateY];
    out.rect[0] = static_cast<float>(l + sx * f[kEffectParams] - target.x);
    out.rect[1] = static_cast<float>(t + sy * f[kEffectParams + 1] - target.y);
    out.rect[2] = static_cast<float>(sx * ew);
    out.rect[3] = static_cast<float>(sy * eh);
    for (int i = 0; i < 4; ++i) out.radii[i] = static_cast<float>(sx * std::max(0.0, f[kRecolor + i]));
    return true;
  }

  bool passthroughClipDifferenceGroup(const Layer& layer, const std::array<uint32_t, 4>& scissor,
                                      const Target& target, std::array<uint32_t, 4>& outScissor,
                                      Cut& outCut) const {
    const double* f = layer.fields;
    if (f[kOpacity] != 1.0) return false;
    if (f[kShadowSigma] != 0.0 || f[kShadowColor + 3] != 0.0) return false;
    if (f[kRadius] != 0.0 || f[kCornerRadii] != 0.0 || f[kCornerRadii + 1] != 0.0 ||
        f[kCornerRadii + 2] != 0.0)
      return false;
    if (!computeClipDifferenceCut(layer, target, outCut)) return false;
    const double* m = f + kMatrix;
    const double s = f[kScale], sx = m[0] * s, sy = m[5] * s;
    const double ax = f[kAnchorX], ay = f[kAnchorY];
    const double l = m[12] + m[0] * (ax - s * ax) + f[kTranslateX];
    const double t = m[13] + m[5] * (ay - s * ay) + f[kTranslateY];
    const double r = l + sx * f[kWidth];
    const double b = t + sy * f[kHeight];
    const double sl = scissor[0], st = scissor[1];
    const double sr = sl + scissor[2], sb = st + scissor[3];
    const auto aligned = [](double v, double lo, double hi) {
      return v <= lo || v >= hi || std::fabs(v - std::round(v)) < 1e-3;
    };
    if (!aligned(l, sl, sr) || !aligned(t, st, sb) || !aligned(b, st, sb)) return false;
    const double cx = outCut.rect[0] + target.x;
    const double cy = outCut.rect[1] + target.y;
    const double cw = outCut.rect[2], ch = outCut.rect[3];
    const double leftReach = std::max(outCut.radii[0], outCut.radii[3]);
    const bool rightCoveredByCut =
        cx + leftReach <= r + 1e-3 && cx + cw >= std::ceil(r) - 1e-3 &&
        cy <= t + 1e-3 && cy + ch >= b - 1e-3;
    if (!aligned(r, sl, sr) && !rightCoveredByCut) return false;
    const double cl = std::clamp(std::round(l), sl, sr);
    const double ct = std::clamp(std::round(t), st, sb);
    const double cr = std::clamp(rightCoveredByCut ? std::ceil(r) : std::round(r), cl, sr);
    const double cb = std::clamp(std::round(b), ct, sb);
    outScissor = {static_cast<uint32_t>(cl), static_cast<uint32_t>(ct),
                  static_cast<uint32_t>(cr - cl), static_cast<uint32_t>(cb - ct)};
    return true;
  }

  // an opaque axis-aligned rectangular plain group with integer edges draws directly into its target
  bool passthroughPlainGroup(const Layer& layer, const std::array<uint32_t, 4>& scissor,
                             std::array<uint32_t, 4>& out) const {
    const double* f = layer.fields;
    if (f[kOpacity] != 1.0) return false;
    if (f[kShadowSigma] != 0.0 || f[kShadowColor + 3] != 0.0) return false;
    if (f[kRadius] != 0.0 || f[kCornerRadii] != 0.0 || f[kCornerRadii + 1] != 0.0 ||
        f[kCornerRadii + 2] != 0.0)
      return false;
    const double* m = f + kMatrix;
    const double s = f[kScale];
    if (m[1] != 0.0 || m[4] != 0.0 || m[3] != 0.0 || m[7] != 0.0 || m[15] != 1.0) return false;
    const double sx = m[0] * s, sy = m[5] * s;
    if (!(sx > 0.0 && sy > 0.0)) return false;
    const double ax = f[kAnchorX], ay = f[kAnchorY];
    const double l = m[12] + m[0] * (ax - s * ax) + f[kTranslateX];
    const double t = m[13] + m[5] * (ay - s * ay) + f[kTranslateY];
    const double r = l + sx * f[kWidth];
    const double b = t + sy * f[kHeight];
    const double sl = scissor[0], st = scissor[1];
    const double sr = sl + scissor[2], sb = st + scissor[3];
    const auto aligned = [](double v, double lo, double hi) {
      return v <= lo || v >= hi || std::fabs(v - std::round(v)) < 1e-3;
    };
    if (!aligned(l, sl, sr) || !aligned(r, sl, sr) || !aligned(t, st, sb) || !aligned(b, st, sb))
      return false;
    const double cl = std::clamp(std::round(l), sl, sr);
    const double ct = std::clamp(std::round(t), st, sb);
    const double cr = std::clamp(std::round(r), cl, sr);
    const double cb = std::clamp(std::round(b), ct, sb);
    out = {static_cast<uint32_t>(cl), static_cast<uint32_t>(ct),
           static_cast<uint32_t>(cr - cl), static_cast<uint32_t>(cb - ct)};
    return true;
  }

  // the surface pixels a group's shape covers, grown by `margin`, as a scissor
  std::array<uint32_t, 4> groupBounds(const Layer& layer, double margin) const {
    double clip[16];
    layerToClip(layer, spaceWidth_, spaceHeight_, clip);
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    for (int corner = 0; corner < 4; corner++) {
      const double x = (corner & 1) * layer.fields[kWidth], y = (corner >> 1) * layer.fields[kHeight];
      const double w = clip[3] * x + clip[7] * y + clip[15];
      const double px = (clip[0] * x + clip[4] * y + clip[12]) / w;
      const double py = (clip[1] * x + clip[5] * y + clip[13]) / w;
      const double sx = (px + 1) * 0.5 * spaceWidth_, sy = (1 - py) * 0.5 * spaceHeight_;
      left = std::min(left, sx);
      right = std::max(right, sx);
      top = std::min(top, sy);
      bottom = std::max(bottom, sy);
    }
    const double l = std::clamp(std::floor(left - margin), 0.0, static_cast<double>(spaceWidth_));
    const double t = std::clamp(std::floor(top - margin), 0.0, static_cast<double>(spaceHeight_));
    const double r = std::clamp(std::ceil(right + margin), l, static_cast<double>(spaceWidth_));
    const double b = std::clamp(std::ceil(bottom + margin), t, static_cast<double>(spaceHeight_));
    return {static_cast<uint32_t>(l), static_cast<uint32_t>(t), static_cast<uint32_t>(r - l),
            static_cast<uint32_t>(b - t)};
  }

  struct BindKey {
    WGPUTextureView texture;
    WGPUTextureView ink;
    bool operator==(const BindKey&) const = default;
  };
  struct BindKeyHash {
    size_t operator()(const BindKey& k) const noexcept {
      return std::hash<uintptr_t>{}(reinterpret_cast<uintptr_t>(k.texture)) ^
             (std::hash<uintptr_t>{}(reinterpret_cast<uintptr_t>(k.ink)) * 0x9e3779b97f4a7c15ULL);
    }
  };

  // a texture's quad bind group, kept while encodes keep drawing it
  WGPUBindGroup bindGroup(WGPUTextureView texture, WGPUTextureView ink) {
    Bound& bound = bound_[{texture, ink}];
    bound.used = true;
    if (!bound.group) bound.group = createBindGroup(texture, ink);
    return bound.group;
  }

  WGPUBindGroup createBindGroup(WGPUTextureView texture, WGPUTextureView ink) {
    WGPUBindGroupEntry entries[4] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT,
                                     WGPU_BIND_GROUP_ENTRY_INIT,
                                     WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].buffer = uniforms_;
    entries[0].size = sizeof(QuadUniforms);
    entries[1].binding = 1;
    entries[1].textureView = texture;
    entries[2].binding = 2;
    entries[2].sampler = cache_->sampler;
    entries[3].binding = 3;
    entries[3].textureView = ink;
    WGPUBindGroupDescriptor groupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    groupDesc.layout = cache_->layout;
    groupDesc.entryCount = 4;
    groupDesc.entries = entries;
    return procs_.deviceCreateBindGroup(device_, &groupDesc);
  }

  WGPUBindGroup matrixBindGroup(WGPUTextureView coverage, WGPUTextureView under) {
    Bound& entry = matrixBound_[{coverage, under}];
    entry.used = true;
    if (entry.group) return entry.group;
    // a frame binds its first tint before the pipeline that shares this layout exists
    prepareColorMatrixLayout();
    WGPUBindGroupEntry entries[3] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT,
                                     WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].buffer = uniforms_;
    entries[0].size = sizeof(MatrixUniforms);
    entries[1].binding = 1;
    entries[1].textureView = coverage;
    entries[2].binding = 2;
    entries[2].textureView = under;
    WGPUBindGroupDescriptor groupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    groupDesc.layout = cache_->matrixLayout;
    groupDesc.entryCount = 3;
    groupDesc.entries = entries;
    return entry.group = procs_.deviceCreateBindGroup(device_, &groupDesc);
  }

  void releaseBound() {
    for (const auto& [_, bound] : bound_) procs_.bindGroupRelease(bound.group);
    bound_.clear();
    for (const auto& [_, bound] : matrixBound_) procs_.bindGroupRelease(bound.group);
    matrixBound_.clear();
  }

  Offscreen createOffscreen(uint32_t width, uint32_t height) {
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.size = {width, height, 1};
    descriptor.format = format_;
    descriptor.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                       WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst;
    Offscreen out;
    out.texture = procs_.deviceCreateTexture(device_, &descriptor);
    out.view = procs_.textureCreateView(out.texture, nullptr);
    return out;
  }

  void releaseOffscreens(bool destroy = false) {
    releaseBound();
    for (const Pooled& pooled : pool_) {
      procs_.textureViewRelease(pooled.offscreen.view);
      glass_.retireTexture(pooled.offscreen.texture, destroy);
    }
    pool_.clear();
    if (under_.texture) {
      procs_.textureViewRelease(under_.view);
      glass_.retireTexture(under_.texture, destroy);
      under_ = {};
    }
  }

  const Procs& procs_;
  WGPUDevice device_;
  GlassRows<Procs> glass_;
  std::shared_ptr<SharedCache> cache_;
  // this encode's material rows and what they read
  std::vector<MaterialOp> materialOps_;
  std::unordered_map<WGPUTexture, BackdropTracker> backdropTrackers_;
  std::vector<GlassExtent> backdropExtents_;
  std::unordered_map<uint32_t, size_t> inkRows_;
  std::vector<DisplacementOp> displacementOps_;
  const GlassMaterials* materials_ = nullptr;
  const std::vector<Layer>* layers_ = nullptr;
  const std::vector<WGPUTextureView>* textures_ = nullptr;
  uint64_t content_ = 0;
  uint64_t prefixHash_ = 0;
  size_t prefixHashed_ = 0;
  WGPUTextureView root_ = nullptr;
  WGPUTexture rootTexture_ = nullptr;
  WGPUQueue queue_ = nullptr;
  // what is under a color matrix group, copied out of its target
  Offscreen under_;
  std::vector<ColorMatrixOp> colorMatrixOps_;
  WGPUTextureFormat format_ = WGPUTextureFormat_Undefined;
  WGPUBuffer uniforms_ = nullptr;
  uint64_t capacity_ = 0;
  std::vector<uint8_t> staging_;
  std::vector<Op> ops_;
  std::unordered_map<BindKey, Bound, BindKeyHash> bound_;
  std::unordered_map<BindKey, Bound, BindKeyHash> matrixBound_;
  // group offscreens by size, each drawn by one group at a time
  std::vector<Pooled> pool_;
  std::vector<WGPUTexture> held_;
  uint64_t heldPixels_ = 0;
  static constexpr uint32_t kPoolBucket = 64;
  // perf: evict unused group offscreens after ~3s of active frames instead of 30s
  // to bound peak Metal graphics memory during continuous screen transitions.
  static constexpr int kPoolIdleEncodes = 180;
  static constexpr double kDirectBlurTaps = 1 << 20;
  // the groups holding a reader of what is under it, and those of them this encode draws into a
  // surface-sized offscreen, by row
  std::vector<bool> reading_;
  std::vector<bool> whole_;
  std::vector<bool> noClipPass_;
  std::vector<Seed> seeds_;
  // the capture material ops this frame by material id, which variable blurs name as their group
  std::unordered_map<uint32_t, size_t> captureRows_;
  uint32_t offscreenWidth_ = 0;
  uint32_t offscreenHeight_ = 0;
  // the pixel space the walk is in: the frame, or the surface whose rows it is building
  uint32_t spaceWidth_ = 0;
  uint32_t spaceHeight_ = 0;
  uint32_t underWidth_ = 0;
  uint32_t underHeight_ = 0;
};

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_FRAME_PROGRAM_H_

#include "glass_program.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

namespace peach_composite {

namespace {

// the uniforms of each skia runtime effect in native/paint/glass_material.h, in its declaration
// order: skia packs runtime effect uniforms tightly, which is the layout the walk's packer writes
constexpr const char* kShapeUniforms = R"(
uniform float2 center;
uniform float2 halfSize;
uniform float radius;
uniform float px;
)";
constexpr const char* kCornerUniforms = "uniform float4 cornerRadii;\n";
constexpr const char* kGroupUniforms = R"(
uniform float groupCount;
uniform float groupSpacing;
uniform float groupOwner;
uniform float4 groupRect[9];
uniform float2 groupInfo[9];
)";
constexpr const char* kMaterialHeadUniforms = R"(
uniform float4 lv[12];
uniform float levels;
uniform float2x2 uvA;
uniform float2 uvB;
)";
constexpr const char* kMaterialUniforms = R"(
uniform float4 refr;
uniform float2 refrT;
uniform float refrOpacity;
uniform float4 blurAlpha;
uniform float4 blurDist;
uniform float blurRadius;
uniform float4 fill;
uniform float fillOn;
uniform float3 bleed;
uniform float3 bleedMix;
uniform float2 bleedDark;
uniform float3x3 faceM;
uniform float3 faceB;
uniform float faceOpacity;
uniform float maxLumaC;
uniform float3x3 bleedM;
uniform float3 bleedB;
uniform float4 shadow;
uniform float4 shadowCol;
uniform float4 ring;
uniform float ringMask;
uniform float4 kfh;
uniform float4 kfh2;
uniform float2 kfhFlags;
)";
constexpr const char* kTintUniforms = "uniform float fillOffset;\n";
constexpr const char* kHighlightUniforms = R"(
uniform float2 dir;
uniform float4 heights;
uniform float4 spreads;
uniform float4 amounts;
uniform float curvature;
)";
constexpr const char* kGlowUniforms = "uniform float opacity;\n";
constexpr const char* kVibrantUniforms = R"(
uniform float3x3 m;
uniform float3 bias;
uniform float4 alphaRow;
uniform float alphaBias;
uniform float clampRgb;
)";
constexpr const char* kCaptureUniforms = R"(
uniform float2 origin;
uniform float f;
uniform float o;
)";
constexpr const char* kDownsampleUniforms = R"(
uniform float2 srcSize;
uniform float2 dstSize;
)";
constexpr const char* kUnionUniforms = R"(
uniform float4 firstRect;
uniform float4 firstCorner;
uniform float4 secondRect;
uniform float4 secondCorner;
uniform float deviceScale;
uniform float fieldPadding;
)";
// glass_material.h kOuterWarpUniforms, then where the group drew its content: content pixels to
// the target and the content's size, the bounds of its decal tiling
constexpr const char* kWarpUniforms = R"(
uniform float2x2 toPoints;
uniform float2 toPointsB;
uniform float2x2 toDevice;
uniform float2 toDeviceB;
uniform float4 warp;
uniform float4 warpRotation;
uniform float2x2 contentMatrix;
uniform float2 contentOffset;
uniform float2 contentSize;
)";
constexpr const char* kVariableBlurDeclarations = R"(
uniform float2 maskOriginHeight;
uniform float radius;
uniform float fillRadius;
uniform float3 fillOpacity;
uniform float plateOpacity;
uniform float3 plateColor;
uniform float cm[20];
)";
constexpr const char* kKernelUniforms = R"(
uniform float4 sampling;
uniform float4 offsets[4];
uniform float4 weights[2];
)";

// every pass draws one quad, described by the first eight vec4s (GlassGeometry): its rect in local
// units, the local to device affine (a, b, tx, c, d, ty as SkMatrix holds them), the viewport scale,
// the reciprocal sizes of the textures it samples, which graphite's image shaders multiply
// coordinates by, the destination copy's origin, the decal texture's size and the points to field
// texel mapping. the effect's own uniforms follow
constexpr const char* kPrelude = R"(
@group(0) @binding(0) var<uniform> ub: array<vec4f, 96>;
@group(0) @binding(1) var texA: texture_2d<f32>;
@group(0) @binding(2) var texB: texture_2d<f32>;
@group(0) @binding(3) var texC: texture_2d<f32>;
@group(0) @binding(4) var clampLinear: sampler;

fn U(i: u32) -> f32 { return ub[(i + 32u) >> 2u][(i + 32u) & 3u]; }
fn G4(i: u32) -> vec4f { return ub[i]; }

struct Varyings {
  @builtin(position) position: vec4f,
  @location(0) local: vec2f,
}

)"
// graphite's cover bounds vertex step and viewport mapping, operation for operation, so a
// fragment's local coordinate rounds as skia's does
R"(
@vertex fn vertexMain(@builtin(vertex_index) index: u32) -> Varyings {
  let b = G4(0u);
  let m = G4(1u);
  let t = G4(2u);
  let d = mat3x3<f32>(m.x, m.w, 0.0, m.y, t.x, 0.0, m.z, t.y, 1.0);
  let a = mix(b.xy, b.zw, vec2<f32>(f32(i32(index) / 2), f32(i32(index) % 2)));
  let f: vec3<f32> = d * vec3<f32>(a, 1.0);
  let devPosition = vec4<f32>(f.xy, 0.0 * f.z, f.z);
  let viewport = vec4<f32>(0.0, 0.0, t.zw);
  var out: Varyings;
  out.position = vec4<f32>(viewport.zw * (devPosition.xy + viewport.xy * devPosition.ww) - sign(viewport.zw) * devPosition.ww, devPosition.zw);
  out.local = a;
  return out;
}

fn sampleA(c: vec2f) -> vec4f { return textureSampleLevel(texA, clampLinear, G4(3u).xy * c, 0.0); }
fn sampleB(c: vec2f) -> vec4f { return textureSampleLevel(texB, clampLinear, G4(3u).zw * c, 0.0); }
)"
// graphite's decal tiling with linear filtering: sample the inset-clamped position and fade by
// how far the clamp moved it
R"(
fn decalC(c: vec2f) -> vec4f {
  let size = G4(5u).zw;
  let clamped = clamp(c, vec2f(0.5), size - vec2f(0.5));
  let error = abs(c - clamped);
  var color = textureSampleLevel(texC, clampLinear, clamped * G4(4u).xy, 0.0);
  color *= max(1.0 - error.x, 0.0);
  color *= max(1.0 - error.y, 0.0);
  return color;
}
)";

constexpr const char* kContinuousSdf = R"(
fn toHalf(v: f32) -> f32 {
  let a = abs(v);
  if (a < 6.1e-5) { return 0.0; }
  var e = floor(log2(a));
  if (exp2(e) > a) { e -= 1.0; }
  if (exp2(e + 1.0) <= a) { e += 1.0; }
  let s = exp2(10.0 - e);
  return sign(v) * floor(a * s + 0.5) / s;
}
fn continuousCornerS(halfSize: vec2f, radius: f32) -> vec2f {
  if (radius > 0.0) {
    return clamp(1.891557216644287 * (vec2f(1.5286649465560913) - halfSize / radius), vec2f(0.0), vec2f(1.0));
  }
  return vec2f(1.0);
}
fn continuousShapeSdf(p: vec2f, halfSize: vec2f, radius: f32) -> vec3f {
  let cornerS = continuousCornerS(halfSize, radius);
  let ap = abs(p);
  let sg = vec2f(select(1.0, -1.0, p.x < 0.0), select(1.0, -1.0, p.y < 0.0));
  if (radius <= 0.0) {
    let dd = ap - halfSize;
    let n = select(vec2f(0.0, 1.0), vec2f(1.0, 0.0), dd.x > dd.y);
    return vec3f(max(dd.x, dd.y), n * sg);
  }
  let rs = radius * 1.5286649465560913;
  let rm = rs + (radius - rs) * max(cornerS.x, cornerS.y);
  let q = ap - halfSize + rm;
  let u = max(vec2f(0.0), (ap - halfSize + rs) / rs);
  let L = length(u);
  let mx = max(u.x, u.y);
  var t = 0.0;
  if (mx != 0.0) { t = clamp(min(u.x, u.y) / mx, 0.0, 1.0); }
  let poly = (((-0.9260540008544922 * t + 3.1560099124908447) * t - 3.6412200927734375) * t + 1.268030047416687) * t + 0.2685309946537018;
  let f = (L + 1.0) - 1.0 / (1.0 - t * t * clamp(L, 0.0, 1.0) * poly);
  let g = length(max(vec2f(0.0), u * 1.5286649 - 0.528665)) * 0.6541655659675598 + 0.3458344340324402;
  let a = f + (g - f) * cornerS.x;
  let b = f + (g - f) * cornerS.y;
  let sgn = select(-1.0, 1.0, u.y > u.x);
  let w = clamp(0.5 - sgn + sgn * t, 0.0, 1.0);
  let d = min(max(q.x, q.y), 0.0) + rs * toHalf(a + (b - a) * w - 1.0);
  let mq = max(q, vec2f(0.0));
  let ln = length(mq);
  var n = select(vec2f(0.0, 1.0), vec2f(1.0, 0.0), q.x > q.y);
  if (ln > 0.0) { n = mq / ln; }
  return vec3f(d, n * sg);
}
)";

constexpr const char* kShapeSdf = R"(
fn shapeSdf(p: vec2f) -> vec3f { return continuousShapeSdf(p, halfSize, radius); }
)";

// glass_material.h kCornerSdf
constexpr const char* kCornerSdf = R"(
fn shapeSdf(p: vec2f) -> vec3f {
  let pair = select(cornerRadii.wz, cornerRadii.xy, p.y < 0.0);
  return continuousShapeSdf(p, halfSize, select(pair.y, pair.x, p.x < 0.0));
}
)";

// glass_material.h kGroupSdf; RESULT is the analytic field's return or the sampled field's
constexpr const char* kGroupSdf = R"(
fn groupField(p: vec2f) -> vec4f {
  var distance = 0.0;
  var gradient = vec2f(0.0);
  var nearest = 1e30;
  var owner = -1.0;
  for (var i = 0; i < 9; i++) {
    if (f32(i) >= groupCount) { break; }
    let member = continuousShapeSdf(p - groupRect[i].xy, groupRect[i].zw, groupInfo[i].x);
    if (groupInfo[i].y < 0.5 && member.x < nearest) {
      nearest = member.x;
      owner = f32(i);
    }
    if (i == 0) {
      distance = member.x;
      gradient = member.yz;
    } else {
      let normal = gradient / max(length(gradient), 0.0001);
      let blend = groupSpacing * (1.0 - dot(normal, member.yz)) * 0.5;
      let t = clamp(0.5 + 0.5 * (member.x - distance) / max(blend, 0.0001), 0.0, 1.0);
      distance = mix(member.x, distance, t) - blend * t * (1.0 - t);
      gradient = mix(member.yz, gradient, t);
    }
  }
  let magnitude = max(length(gradient), 0.05);
  let own = select(0.0, 1.0, owner == groupOwner);
RESULT
}
fn shapeSdf(p: vec2f) -> vec3f { return groupField(p + center).xyz; }
)";
constexpr const char* kGroupResult = R"(
  return vec4f(distance / magnitude, gradient / magnitude, own);
)";
constexpr const char* kSampledResult = R"(
  if (groupSpacing > 0.0) { return vec4f(distance / magnitude, gradient / magnitude, own); }
  let value = decalC(p * G4(6u).x + G4(6u).yz);
  if (value.a < 0.5) { return vec4f(10000.0, 1.0, 0.0, own); }
  var normal = vec2f(value.g, value.b);
  normal /= max(length(normal), 1e-6);
  return vec4f(value.r / value.a, normal, own);
)";

constexpr const char* kPyramidSampling = R"(
fn lvl(i: f32, uv: vec2f) -> vec4f {
  if (i < 0.5) { return sampleA(uv * lv[0].zw); }
  for (var k = 1; k < 12; k++) {
    if (f32(k) == i) {
      let r = lv[k];
      let c = uv * r.zw;
      return sampleB(clamp(c, vec2f(0.5), r.zw - vec2f(0.5)) + r.xy);
    }
  }
  return vec4f(0.0);
}
fn mip(uv: vec2f, lod0: f32) -> vec4f {
  let lod = clamp(lod0, 0.0, levels - 1.0);
  let l0 = floor(lod);
  let f = lod - l0;
  let a = lvl(l0, uv);
  if (f <= 0.0) { return a; }
  return mix(a, lvl(min(l0 + 1.0, levels - 1.0), uv), f);
}
fn lodOf(r: f32) -> f32 {
  var x = r;
  if (r < 2.0) { x = r * 0.5 + 1.0; }
  return max(0.0, log2(x));
}
)";

// glass_material.h kMaterialBody. SHAPE becomes the shape's own sample or the group member's
// claim on the fragment
// glass_material.h kVariableBlurBody; its 1 by 384 radius mask is texC
constexpr const char* kVariableBlurBody = R"(
fn vblur(uv: vec2f, r: f32) -> vec4f {
  let lod = lodOf(r);
  let o = lod * 0.25 / lv[0].zw;
  return 0.25 * (mip(uv + o, lod) + mip(uv - o, lod) + mip(uv + vec2f(o.x, -o.y), lod) + mip(uv + vec2f(-o.x, o.y), lod));
}
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let p = in.local;
  let j = clamp((p.y - maskOriginHeight.x) / maskOriginHeight.y * 384.0 - 0.5, 0.0, 383.0);
  let m = textureSampleLevel(texC, clampLinear, vec2f(0.5, j + 0.5) / vec2f(1.0, 384.0), 0.0).rg;
  let r = radius * m.x;
  let uv = uvA * p + uvB;
  let base = vblur(uv, r);
  var c = base.rgb / max(base.a, 1e-6);
  let flod = lodOf(fillRadius);
  let o = flod * 0.25 / lv[0].zw;
  let filled = 0.5 * (mip(uv + o, flod) + mip(uv - o, flod));
  let f = filled.rgb / max(filled.a, 1e-6);
  let fo = fillOpacity * m.y;
  let mixed = fo.x * min(c, f) + fo.y * max(c, f) + (1.0 - fo.x - fo.y) * c;
  c = mix(mixed, f, fo.z);
  c = mix(c, plateColor, plateOpacity);
  let v = vec4f(c, 1.0);
  return clamp(vec4f(dot(v, vec4f(cm[0], cm[1], cm[2], cm[3])) + cm[4],
                     dot(v, vec4f(cm[5], cm[6], cm[7], cm[8])) + cm[9],
                     dot(v, vec4f(cm[10], cm[11], cm[12], cm[13])) + cm[14],
                     dot(v, vec4f(cm[15], cm[16], cm[17], cm[18])) + cm[19]), vec4f(0.0), vec4f(1.0));
}
)";

constexpr const char* kMaterialBody = R"(
fn straight(c: vec4f) -> vec3f { return c.rgb / max(c.a, 1e-6); }
fn G(x: f32) -> f32 {
  let t = clamp(x * 0.70710678 * 0.25 + 0.5, 0.0, 1.0) * 4.0 - 2.0;
  let t2 = t * t;
  let p = ((0.0029544830322265625 * t2 - 0.034454345703125) * t2 + 0.168212890625) * t2 - 0.560546875;
  return p * t + 0.5;
}
fn disp(amt: f32, invH: f32, d: f32) -> f32 {
  let s = clamp(-d * invH, 0.0, 1.0);
  return amt - clamp(sqrt(max((2.0 - s) * s, 0.0)), 0.0, 1.0) * amt;
}
fn blurAt(dd: f32) -> f32 {
  var acc = 0.0;
  for (var i = 0; i < 3; i++) {
    let den = blurDist[i + 1] - blurDist[i];
    var w = 0.0;
    if (den != 0.0) { w = clamp((dd - blurDist[i]) / den, 0.0, 1.0); }
    acc += blurAlpha[i + 1] * w;
  }
  return (blurAlpha[0] - acc) * blurRadius;
}
fn faceMatrix(c0: vec3f) -> vec3f {
  var c = c0;
  if (maxLumaC > 0.0) {
    let l = dot(c, vec3f(0.2126, 0.7152, 0.0722));
    let q = clamp(1.0 - l * maxLumaC, 0.0, 1.0);
    c = q * l + (q * c - q * l) * (1.0 + 0.3 * (1.0 - q));
  }
  return faceM * c + faceB;
}
fn effectMain(p: vec2f) -> vec4f {
SHAPE
  let d = s.x;
  let n = s.yz;
  let fw = (abs(n.x) + abs(n.y)) * px;
  let cov = clamp(0.5 - d / max(fw, 1e-4), 0.0, 1.0);
  let uv = uvA * p + uvB;
  let g = uvA * n;

  var hl = 0.0;
  if (kfh.z > 0.0) {
    let e = kfh2.y + d;
    let nd = -e;
    let hw = fw * 0.5;
    var skip = false;
    var m = 0.0;
    var k2 = 0.0;
    if (kfhFlags.x > 0.5) {
      skip = e >= hw || cov >= 1.0;
      m = 1.0;
      k2 = 1.0 - cov;
    } else {
      skip = e >= hw || kfh.z + hw <= nd;
      let ss = clamp(nd / kfh.z, 0.0, 1.0);
      m = select(0.0, 1.0, 1.0 - ss != 0.0) * 0.25 + 0.75 * (1.0 - ss);
      k2 = clamp((e + kfh.z) / fw + 0.5, 0.0, 1.0);
    }
    let w = m * k2 * clamp(nd / fw + 0.5, 0.0, 1.0);
    let invSp = 1.0 / max(1.0 - kfh.w, 1e-6);
    let t = dot(kfh.xy, n);
    let v1 = clamp((t - kfh.w) * invSp, 0.0, 1.0) * w;
    let v2 = clamp((-t - kfh.w) * invSp, 0.0, 1.0) * w;
    let r = v1 / max(kfh2.x * (1.0 - v1) + 1.0, 1e-6) + v2 / max(kfh2.x * (1.0 - v2) + 1.0, 1e-6);
    if (!skip) { hl = r; }
  }
  var rg = 0.0;
  if (ring.w > 0.0) {
    let inv = 1.0 / max(ring.z, 1e-6);
    let a1 = shapeSdf(p - center - vec2f(0.0, ring.x)).x * inv;
    let band = clamp(G(a1) - G(a1 + ring.y * inv), 0.0, 1.0);
    rg = ring.w * band * (1.0 + (cov - 1.0) * ringMask);
    if (!(cov > 0.0 || ringMask < 1.0)) { rg = 0.0; }
  }
)"
  // the drop shadow is a gaussian of sigma ShadowRadius / sqrt 2; the ring keeps sigma R
R"(
  let sh = shadow.w * G(shapeSdf(p - center + vec2f(shadow.x, -shadow.y)).x * shadow.z * 1.41421356);
  if (cov <= 0.0 && sh < 1e-6 && hl < 1e-6 && rg < 1e-6) { return vec4f(0.0); }

  let di = disp(refr.x, refr.y, d);
  var face = straight(mip(uv + di * g, lodOf(blurAt(di + d))));
  if (fillOn > 0.0) {
    let lod = lodOf(fill.x);
    let o = lod * 0.25 / lv[0].zw;
    let bf = straight(0.5 * (mip(uv + o, lod) + mip(uv - o, lod)));
    let mixd = fill.y * max(face, bf) + fill.z * min(face, bf) + (1.0 - fill.y - fill.z) * face;
    face = mixd + (bf - mixd) * fill.w;
  }
  if (refrOpacity > 0.0) {
    let dout = disp(refr.z, refr.w, d);
    let s2 = mip(uv + dout * g, lodOf(blurAt(dout + d))).rgb;
    let wr = clamp((d - refrT.x) / (refrT.y - refrT.x), 0.0, 1.0) * refrOpacity;
    face = face + (s2 - face) * wr;
  }
  if (faceOpacity > 0.0) { face = face + (faceMatrix(face) - face) * faceOpacity; }
  if (bleedMix.z != 0.0) {
    let db = disp(bleed.x, bleed.y, d);
    let bc = bleedM * straight(mip(uv + db * g, lodOf(bleed.z))) + bleedB;
    let bden = bleedMix.y - bleedMix.x;
    var wb = 0.0;
    if (bden != 0.0) { wb = clamp((d - bleedMix.x) / bden, 0.0, 1.0); }
    let lum = clamp(dot(face, vec3f(0.2125, 0.7154, 0.0721)), 0.0, 1.0);
    var q = bleedDark.x * lum + bleedDark.y;
    q = q * q * wb;
    q = q * q * bleedMix.z;
    face = face + (bc - face) * q;
  }

  let shc = shadowCol * sh;
  var o = shc + (vec4f(face, 1.0) - shc) * cov;
  o = o * (1.0 - rg);
  o.a += rg;
  if (hl > 1e-6) {
    let a = o.a;
    let s0 = straight(lvl(0.0, uv));
    var s1 = s0;
    if (faceOpacity > 0.0) {
      var f2 = faceMatrix(s0);
      if (kfhFlags.y > 0.5) {
        if (kfh2.z < 0.0) { f2 = min(f2, s0); } else { f2 = max(f2, s0); }
      }
      s1 = s0 + (f2 - s0) * (faceOpacity * hl);
    }
    let inv = 1.0 - a;
    let full = a >= 1.0;
    var c = s1 * inv + o.rgb;
    var basec = s0;
    if (full) {
      c = o.rgb;
      basec = vec3f(0.0);
    }
    let bias = kfh2.z * hl;
    let c2 = (bias * (3.0 - 2.0 * c) + 1.0) * c;
    let na = inv * hl * kfh2.w + a;
    o = vec4f(c2 - (1.0 - na) * basec, na);
  }
  return o;
}
)";

constexpr const char* kTintBody = R"(
fn bezier(x: f32) -> f32 {
  var t = x;
  for (var i = 0; i < 8; i++) {
    let mt = 1.0 - t;
    let xt = 3.0 * mt * mt * t * 0.60938 + 3.0 * mt * t * t * 0.47124 + t * t * t;
    let dx = 3.0 * mt * mt * 0.60938 + 6.0 * mt * t * (0.47124 - 0.60938) + 3.0 * t * t * (1.0 - 0.47124);
    t = clamp(t - (xt - x) / max(dx, 1e-4), 0.0, 1.0);
  }
  let mt = 1.0 - t;
  return 3.0 * mt * mt * t * 0.00663 + 3.0 * mt * t * t * 0.99115 + t * t * t;
}
fn effectMain(p: vec2f) -> vec4f {
SHAPE
  let fw = (abs(s.y) + abs(s.z)) * px;
  var ga = 1.0;
  if (!(s.x <= 0.0)) {
    if (s.x >= 10.0) { ga = 0.0; } else { ga = 1.0 - bezier(s.x / 10.0); }
  }
  let k = ga * clamp(0.5 - (s.x + fillOffset) / max(fw, 1e-4), 0.0, 1.0);
  return vec4f(k * 0.25);
}
)";

constexpr const char* kHighlightBody = R"(
fn band(e: f32, fw: f32, h: f32, sc: f32, dd: f32, curv: f32, lin: f32) -> f32 {
  let s = clamp(e / h, 0.0, 1.0);
  let st = select(0.0, 1.0, s < 1.0);
  var prof = st + ((1.0 - s) - st) * curv;
  if (lin > 0.5) { prof = 1.0 - s; }
  let aa = clamp(e / fw + 0.5, 0.0, 1.0) * clamp((h - e) / fw + 0.5, 0.0, 1.0);
  return prof * aa * clamp((dd - sc) / max(1.0 - sc, 1e-6), 0.0, 1.0);
}
fn sch(x: f32, b: f32) -> f32 { return x / max(1.0 + b - b * x, 1e-6); }
fn effectMain(p: vec2f) -> vec4f {
SHAPE
  let fw = (abs(s.y) + abs(s.z)) * px;
  let e = -s.x;
  if (e < -5.0) { return vec4f(0.0); }
  let t = dot(dir, s.yz);
  let h = sch(band(e, fw, heights.x, spreads.x, t, curvature, 0.0), amounts.x)
    + sch(band(e, fw, heights.z, spreads.z, t, 0.0, 1.0), amounts.y)
    + sch(band(e, fw, heights.y, spreads.y, -t, curvature, 0.0), amounts.z)
    + sch(band(e, fw, heights.w, spreads.w, -t, 0.0, 1.0), amounts.w);
  return vec4f(max(h, 0.0) * 0.25);
}
)";

constexpr const char* kGlowBody = R"(
fn effectMain(p: vec2f) -> vec4f {
SHAPE
  let fw = max((abs(s.y) + abs(s.z)) * px, 1e-4);
  let coverage = clamp(0.5 - s.x / fw, 0.0, 1.0);
  return vec4f(coverage * opacity * 0.25);
}
)";

constexpr const char* kShapeSample = "  let s = shapeSdf(p - center);";
constexpr const char* kOwnedSample =
    "  let field = groupField(p);\n  if (field.w < 0.5) { return vec4f(0.0); }\n  let s = field.xyz;";

// a material layer composited through vibrantColorMatrix, reading the destination it replaces
// from its copy in texA, offset by the copy's origin
constexpr const char* kVibrantMain = R"(
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let src = clamp(effectMain(in.local), vec4f(0.0), vec4f(1.0));
  let dd = textureLoad(texA, vec2i(in.position.xy - G4(5u).xy), 0);
  var u = vec3f(0.0);
  if (dd.a > 0.0) { u = dd.rgb / dd.a; }
  var v = m * u + bias;
  v = mix(v, clamp(v, vec3f(0.0), vec3f(1.0)), clampRgb);
  let va = clamp(dot(alphaRow, vec4f(u, dd.a)) + alphaBias, 0.0, 1.0);
  let vv = vec4f(v * va, va) * (4.0 * src.a);
  return vv + (1.0 - vv.a) * dd;
}
)";
constexpr const char* kLocalMain = R"(
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f { return effectMain(in.local); }
)";

constexpr const char* kCaptureBody = R"(
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let c = origin + in.local * f;
  return 0.25 * (sampleA(c + vec2f(-o, -o)) + sampleA(c + vec2f(o, -o)) + sampleA(c + vec2f(-o, o)) + sampleA(c + vec2f(o, o)));
}
)";
constexpr const char* kDownsampleBody = R"(
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let c = in.local / dstSize * srcSize;
  let a = 1.9601;
  let b = 3.9207;
  var s = 0.1055 * sampleA(c);
  s += 0.0902 * (sampleA(c + vec2f(a, 0.0)) + sampleA(c - vec2f(a, 0.0)) + sampleA(c + vec2f(0.0, a)) + sampleA(c - vec2f(0.0, a)));
  s += 0.0771 * (sampleA(c + vec2f(a, a)) + sampleA(c + vec2f(-a, a)) + sampleA(c + vec2f(a, -a)) + sampleA(c - vec2f(a, a)));
  s += 0.0564 * (sampleA(c + vec2f(b, 0.0)) + sampleA(c - vec2f(b, 0.0)) + sampleA(c + vec2f(0.0, b)) + sampleA(c - vec2f(0.0, b)));
  return s / 1.0003;
}
)";
constexpr const char* kUnionBody = R"(
fn element(p: vec2f, rect: vec4f, corner: vec4f) -> vec3f {
  if (rect.z <= 0.0 || rect.w <= 0.0) { return vec3f(10000.0, 0.0, 0.0); }
  let radius = min(corner.x, min(rect.z, rect.w));
  return continuousShapeSdf(p - rect.xy, rect.zw, radius);
}
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let p = in.local;
  let a = element(p / deviceScale, firstRect, firstCorner);
  let b = element(p / deviceScale, secondRect, secondCorner);
  if (fieldPadding < 0.0) { return vec4f(select(b, a, a.x < b.x), 1.0); }
  let q = p / deviceScale;
  let av = abs(q.x - firstRect.x) <= firstRect.z + fieldPadding &&
           abs(q.y - firstRect.y) <= firstRect.w + fieldPadding;
  let bv = abs(q.x - secondRect.x) <= secondRect.z + fieldPadding &&
           abs(q.y - secondRect.y) <= secondRect.w + fieldPadding;
  if (!av && !bv) { return vec4f(0.0); }
  return vec4f(select(b, a, av && (!bv || a.x < b.x)), 1.0);
}
)";
constexpr const char* kKernelBody = R"(
fn pair(center: vec2f, offset: vec2f) -> vec4f {
  return sampleA(center + offset) + sampleA(center - offset);
}
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let center = in.local * sampling.xy;
  let downsample = sampling.z > 0.0;
  let first = weights[0];
  let second = weights[1];
  var sum = vec4f(0.0);
  if (downsample) { sum = sampleA(center) * first.x; }
  sum += pair(center, offsets[0].xy) * select(first.x, first.y, downsample);
  sum += pair(center, offsets[0].zw) * select(first.y, first.z, downsample);
  sum += pair(center, offsets[1].xy) * select(first.z, first.w, downsample);
  sum += pair(center, offsets[1].zw) * select(first.w, second.x, downsample);
  sum += pair(center, offsets[2].xy) * select(second.x, second.y, downsample);
  sum += pair(center, offsets[2].zw) * select(second.y, second.z, downsample);
  sum += pair(center, offsets[3].xy) * select(second.z, second.w, downsample);
  return sum;
}
)";

// sampledSdfWarpEffect with kContentWarpComposition and kOuterWarpBody: the union field in texC
// under clamp tiling, the content in texA, decal over its own size
constexpr const char* kWarpBody = R"(
fn shapeSdf(p: vec2f) -> vec3f {
  let c = toDevice * (p + center) + toDeviceB;
  let value = textureSampleLevel(texC, clampLinear, (c * G4(6u).x + G4(6u).yz) * G4(4u).xy, 0.0);
  if (value.a < 0.5) { return vec3f(10000.0, 1.0, 0.0); }
  var normal = vec2f(value.g, value.b);
  normal /= max(length(normal), 1e-6);
  return vec3f(value.r / value.a, normal);
}
fn compositeWarp(p: vec2f, source: vec2f, coverage: f32) -> vec4f {
  let clamped = clamp(source, vec2f(0.5), contentSize - vec2f(0.5));
  let error = abs(source - clamped);
  var color = sampleA(contentMatrix * clamped + contentOffset);
  color *= max(1.0 - error.x, 0.0);
  color *= max(1.0 - error.y, 0.0);
  return color * coverage;
}
@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {
  let p = in.local;
  let point = toPoints * p + toPointsB;
  let q = point - center;
  let sdf = shapeSdf(q);
  let extent = abs(toDevice[0]) * halfSize.x + abs(toDevice[1]) * halfSize.y;
  let mapOrigin = floor(toDevice * center + toDeviceB - extent);
  let pixel = p - mapOrigin;
  let quad = floor(pixel * 0.5) * 2.0;
  let lane = floor(pixel) - quad;
  let q00 = toPoints * (mapOrigin + quad + 0.5) + toPointsB - center;
  let stepX = toPoints * vec2f(1.0, 0.0);
  let stepY = toPoints * vec2f(0.0, 1.0);
  let d00 = shapeSdf(q00).x;
  let d10 = shapeSdf(q00 + stepX).x;
  let d01 = shapeSdf(q00 + stepY).x;
  let d11 = shapeSdf(q00 + stepX + stepY).x;
  let fw = max(abs(mix(d10 - d00, d11 - d01, lane.y)) + abs(mix(d01 - d00, d11 - d10, lane.x)), 1e-4);
  var oval = vec2f(q.x, halfSize.x * q.y / halfSize.y);
  oval /= max(length(oval), 1e-6);
  var n = mix(sdf.yz, oval, warpRotation.z);
  n /= max(length(n), 1e-6);
  let e = sdf.x + warp.z;
  let inward = -e;
  let maskIn = inward - warp.w;
  let coverage = select(clamp(maskIn / fw + 0.5, 0.0, 1.0), 0.0, maskIn < -5.0);
  if (coverage < 1.0 / 255.0) { return compositeWarp(p, p, 0.0); }
  let h = clamp(inward / warp.x, 0.0, 1.0);
  let flatProfile = select(1.0, 0.7071067981719971, h < 1.0);
  let fall = mix(flatProfile, sqrt(max(0.0, 1.0 - (1.0 - h) * (1.0 - h))), warp.y);
  let rotated = vec2f(n.x * warpRotation.x - n.y * warpRotation.y, n.x * warpRotation.y + n.y * warpRotation.x);
  var field = rotated * (1.0 - fall) * clamp((e + warp.x) / fw + 0.5, 0.0, 1.0);
  field = vec2f(toHalf(field.x), toHalf(field.y));
  let source = toDevice * (point + warpRotation.w * field) + toDeviceB;
  return compositeWarp(p, source, toHalf(coverage));
}
)";

void replace(std::string& text, const std::string& from, const std::string& to) {
    const size_t at = text.find(from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
}

}  // namespace

UniformLayout parseUniforms(const std::string& declarations) {
    UniformLayout layout;
    std::istringstream lines(declarations);
    std::string word;
    int offset = 0;
    while (lines >> word) {
        if (word != "uniform") continue;
        std::string type, name;
        lines >> type >> name;
        if (type == "shader") continue;
        if (!name.empty() && name.back() == ';') name.pop_back();
        int count = 1;
        const size_t bracket = name.find('[');
        const bool array = bracket != std::string::npos;
        if (array) {
            count = std::atoi(name.c_str() + bracket + 1);
            name = name.substr(0, bracket);
        }
        int size = 1;
        std::string wgsl = "f32";
        if (type == "float2") size = 2, wgsl = "vec2f";
        else if (type == "float3") size = 3, wgsl = "vec3f";
        else if (type == "float4") size = 4, wgsl = "vec4f";
        else if (type == "float2x2") size = 4, wgsl = "mat2x2f";
        else if (type == "float3x3") size = 9, wgsl = "mat3x3f";
        layout.uniforms.push_back({name, offset, size * count});
        const std::string declared = array ? "array<" + wgsl + ", " + std::to_string(count) + ">" : wgsl;
        layout.declarations += "var<private> " + name + ": " + declared + ";\n";
        for (int i = 0; i < count; i++) {
            std::string args;
            for (int k = 0; k < size; k++) {
                args += (k ? ", U(" : "U(") + std::to_string(offset + i * size + k) + "u)";
            }
            const std::string target = array ? name + "[" + std::to_string(i) + "]" : name;
            layout.loader += "  " + target + " = " + (size == 1 ? args : wgsl + "(" + args + ")") + ";\n";
        }
        offset += size * count;
    }
    layout.floats = offset;
    return layout;
}

int UniformLayout::offsetOf(const char* name) const {
    for (const Uniform& u : uniforms)
        if (u.name == name) return u.offset;
    return -1;
}

static std::string module(const UniformLayout& layout, const std::string& body) {
    // each entry point loads its uniforms first
    std::string text = std::string(kPrelude) + layout.declarations + "fn loadUniforms() {\n" +
                       layout.loader + "}\n" + body;
    replace(text, "@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {",
            "@fragment fn fragmentMain(in: Varyings) -> @location(0) vec4f {\n  loadUniforms();");
    return text;
}

GlassSource glassSource(GlassEffect effect, GlassShape shape) {
    const bool group = shape == GlassShape::kGroup || shape == GlassShape::kSampled;
    const bool corners = shape == GlassShape::kCorners;
    std::string shapeUniforms =
            std::string(kShapeUniforms) + (group ? kGroupUniforms : corners ? kCornerUniforms : "");
    std::string shapeCode = kContinuousSdf;
    if (group) {
        std::string sdf = kGroupSdf;
        replace(sdf, "RESULT", shape == GlassShape::kSampled ? kSampledResult : kGroupResult);
        shapeCode += sdf;
    } else {
        shapeCode += corners ? kCornerSdf : kShapeSdf;
    }
    const std::string sample = group ? kOwnedSample : kShapeSample;
    GlassSource out;
    std::string body;
    switch (effect) {
        case GlassEffect::kMaterial:
            out.layout = parseUniforms(std::string(kMaterialHeadUniforms) + shapeUniforms + kMaterialUniforms);
            body = shapeCode + kPyramidSampling + kMaterialBody + kLocalMain;
            break;
        case GlassEffect::kTint:
            out.layout = parseUniforms(shapeUniforms + kTintUniforms + kVibrantUniforms);
            body = shapeCode + kTintBody + kVibrantMain;
            break;
        case GlassEffect::kHighlight:
            out.layout = parseUniforms(shapeUniforms + kHighlightUniforms + kVibrantUniforms);
            body = shapeCode + kHighlightBody + kVibrantMain;
            break;
        case GlassEffect::kGlow:
            out.layout = parseUniforms(shapeUniforms + kGlowUniforms + kVibrantUniforms);
            body = shapeCode + kGlowBody + kVibrantMain;
            break;
        case GlassEffect::kCapture:
            out.layout = parseUniforms(kCaptureUniforms);
            body = kCaptureBody;
            break;
        case GlassEffect::kDownsample:
            out.layout = parseUniforms(kDownsampleUniforms);
            body = kDownsampleBody;
            break;
        case GlassEffect::kUnion:
            out.layout = parseUniforms(kUnionUniforms);
            body = std::string(kContinuousSdf) + kUnionBody;
            break;
        case GlassEffect::kKernel:
            out.layout = parseUniforms(kKernelUniforms);
            body = kKernelBody;
            break;
        case GlassEffect::kWarp:
            out.layout = parseUniforms(std::string(kShapeUniforms) + kWarpUniforms);
            body = std::string(kContinuousSdf) + kWarpBody;
            break;
        case GlassEffect::kVariableBlur: {
            out.layout = parseUniforms(std::string(kMaterialHeadUniforms) + kVariableBlurDeclarations);
            // normalizeEdges: a level's texels past its edge fade out with it
            std::string sampling = kPyramidSampling;
            replace(sampling, "return sampleB(clamp(c, vec2f(0.5), r.zw - vec2f(0.5)) + r.xy);",
                    "let cov = clamp(c + vec2f(0.5), vec2f(0.0), vec2f(1.0)) * clamp(r.zw + vec2f(0.5) - c, vec2f(0.0), vec2f(1.0));\n"
                    "      return sampleB(clamp(c, vec2f(0.5), r.zw - vec2f(0.5)) + r.xy) * cov.x * cov.y;");
            body = sampling + kVariableBlurBody;
            break;
        }
    }
    replace(body, "SHAPE", sample);
    out.wgsl = module(out.layout, body);
    return out;
}

// SdfField's quartzcore kernels (native/paint/sdf_field.h)
FieldKernel fieldDownsampleKernel(int factor, int axis) {
    constexpr float down4[] = {1.971685648f, 3.943552256f, 5.915776253f,
                               7.888525486f, 9.861953735f, 11.836200714f};
    constexpr float down2[] = {1.951326489f, 3.903566837f, 5.857567310f};
    FieldKernel kernel;
    kernel.downsample = true;
    if (factor == 4) {
        kernel.weights = {0.1889936924f, 0.1690071374f, 0.1208575517f, 0.0691098869f,
                          0.03159967065f, 0.01155237015f, 0.003376520006f, 0};
        for (int i = 0; i < 6; i++) kernel.offsets[2 * i + axis] = down4[i];
    } else {
        kernel.weights = {0.2534249127f, 0.2094564736f, 0.1182464585f, 0.04558461905f, 0, 0, 0, 0};
        for (int i = 0; i < 3; i++) kernel.offsets[2 * i + axis] = down2[i];
    }
    return kernel;
}

FieldKernel fieldNarrowKernel(float variance, int axis) {
    double gaussian[14];
    double total = 0;
    for (int i = 0; i < 14; i++) {
        gaussian[i] = std::exp(-0.5 * i * i / variance);
        if (i > 0) total += gaussian[i];
    }
    total = gaussian[0] + 2 * total;
    for (double& weight : gaussian) weight /= total;
    FieldKernel kernel;
    kernel.offsets[axis] = gaussian[1] / (gaussian[1] + gaussian[0] * 0.5);
    double retained[6] = {};
    for (int i = 2; i <= 12; i += 2) {
        const double weight = gaussian[i] + gaussian[i + 1];
        if (weight < 0.002) continue;
        const int pair = i / 2;
        retained[pair - 1] = weight;
        kernel.offsets[pair * 2 + axis] = i + gaussian[i + 1] / weight;
        kernel.weights[pair] = weight;
    }
    kernel.weights[0] = 0.5 - ((retained[0] + retained[1] + retained[2]) + (retained[3] + retained[4]) +
                               retained[5]);
    return kernel;
}

}  // namespace peach_composite

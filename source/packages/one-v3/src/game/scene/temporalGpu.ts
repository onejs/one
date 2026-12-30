import { viewPointWGSL } from './screenDepth'
import type { EffectGpu } from './effectGpu'
import type { motionGpu } from './motionGpu'

const temporalFrameWGSL = /* wgsl */ `
struct TemporalFrame {
  // pixels of the scene and of the display
  size: vec4f,
  // the camera's part of the display
  region: vec4f,
  grain: vec4f,
  // how far this frame's image is shifted, in scene pixels
  jitter: vec2f,
  fresh: f32,
  unused: f32,
}
`

const sharedWGSL = /* wgsl */ `
${temporalFrameWGSL}
fn toLuma(c: vec4f) -> vec4f {
  return vec4f(dot(c.rgb, vec3f(0.25, 0.5, 0.25)), dot(c.rgb, vec3f(0.5, 0.0, -0.5)), dot(c.rgb, vec3f(-0.25, 0.5, -0.25)), c.a);
}
// adjacent cameras share the history textures. bilinear taps stay inside this viewport.
fn historyPixel(at: vec2f) -> vec2f {
  return clamp(at, temporal.region.xy + 0.5, temporal.region.xy + temporal.region.zw - 0.5);
}
`

// once for each scene pixel: where it was a frame ago, and whether the gathered image still holds there
const surveyWGSL = /* wgsl */ `
${sharedWGSL}
struct MotionFrame { previousViewProjection: mat4x4f, jitter: vec4f }
@group(1) @binding(0) var<uniform> motion: MotionFrame;
@group(1) @binding(1) var movement: texture_2d<f32>;
@group(2) @binding(0) var<uniform> temporal: TemporalFrame;
@group(2) @binding(1) var history: texture_2d<f32>;
@group(2) @binding(2) var gathered: texture_2d<f32>;
@group(2) @binding(3) var linearSampler: sampler;

${viewPointWGSL}

struct Survey {
  // the way back in display pixels, how wrong the gathered image is there (below 0 is unknown), and
  // how far it has been drifting from the scene
  @location(0) past: vec4f,
  // mean color of the pixels around, and how much they vary
  @location(1) around: vec4f,
}

// from where this pixel is to where it was a frame ago, in NDC
fn moved(pixel: vec2i, depthValue: f32) -> vec2f {
  let hit = textureLoad(movement, pixel, 0);
  if (hit.z > 0.0) { return hit.xy / hit.z; }
  let uv = (vec2f(pixel) + 0.5 - temporal.jitter - frame.region.xy) / frame.region.zw;
  let ndc = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let z = vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w);
  let view = viewPoint(ndc, depthValue, frame.timeWeight, z, frame.params.z > 0.0);
  let world = frame.eye.xyz + view.x * frame.right.xyz + view.y * frame.up.xyz + view.z * frame.forward.xyz;
  let clip = motion.previousViewProjection * vec4f(world, 1.0);
  if (clip.w <= 0.00001) { return vec2f(8.0); }
  return clip.xy / clip.w - ndc;
}

@fragment fn temporalSurvey(@builtin(position) at: vec4f) -> Survey {
  let base = vec2i(at.xy);
  let low = vec2i(frame.region.xy);
  let high = low + vec2i(frame.region.zw) - 1;
  var mean = vec4f(0.0);
  var square = vec4f(0.0);
  var front = 2.0;
  var frontPixel = base;
  for (var dy = -1; dy <= 1; dy++) {
    let py = clamp(base.y + dy, low.y, high.y);
    for (var dx = -1; dx <= 1; dx++) {
      let pixel = vec2i(clamp(base.x + dx, low.x, high.x), py);
      let color = toLuma(clamp(textureLoad(source, pixel, 0), vec4f(0.0), vec4f(1.0)));
      mean += color;
      square += color * color;
      let depthValue = textureLoad(depth, pixel, 0);
      if (depthValue < front) {
        front = depthValue;
        frontPixel = pixel;
      }
    }
  }
  mean /= 9.0;
  let spread = sqrt(max(square / 9.0 - mean * mean, vec4f(0.0)));
  let around = vec4f(mean.xyz, max(spread.x, max(spread.y, spread.z)));

  // the nearest surface moves the pixel, so an edge keeps its smoothing while it travels
  let shift = moved(frontPixel, front) * vec2f(0.5, -0.5) * temporal.region.zw;
  let scale = temporal.region.zw / frame.region.zw;
  let prior = temporal.region.xy + (at.xy - temporal.jitter - frame.region.xy) * scale + shift;
  if (temporal.fresh > 0.0 || any(prior < temporal.region.xy - scale) || any(prior > temporal.region.xy + temporal.region.zw + scale)) {
    return Survey(vec4f(0.0, 0.0, -1.0, 0.0), around);
  }
  // the gathered image says what each new sample should be. it stays while it is right about them,
  // even where they miss a thin line, and goes where something moved away or the light changed
  let invSize = 1.0 / temporal.size.zw;
  let uvLo = (temporal.region.xy + 0.5) * invSize;
  let uvHi = (temporal.region.xy + temporal.region.zw - 0.5) * invSize;
  let uvPrior = prior * invSize;
  let uvScale = scale * invSize;
  var expected = vec4f(0.0);
  var expectedSquare = vec4f(0.0);
  for (var dy = -1; dy <= 1; dy++) {
    let uy = clamp(uvPrior.y + f32(dy) * uvScale.y, uvLo.y, uvHi.y);
    for (var dx = -1; dx <= 1; dx++) {
      let ux = clamp(uvPrior.x + f32(dx) * uvScale.x, uvLo.x, uvHi.x);
      let guess = toLuma(textureSampleLevel(history, linearSampler, vec2f(ux, uy), 0.0));
      expected += guess;
      expectedSquare += guess * guess;
    }
  }
  let expectedMean = expected / 9.0;
  let texture = sqrt(max(expectedSquare / 9.0 - expectedMean * expectedMean, vec4f(0.0)));
  let miss = (mean - expectedMean) / (0.35 * max(texture, spread) + 0.01);
  let worst = max(max(abs(miss.x), abs(miss.y)), max(abs(miss.z), abs(miss.w)));
  // a sample that misses a thin line is wrong one way and then the other. a change stays on one side
  // and a large miss is something new, which counts at once
  let before = textureSampleLevel(gathered, linearSampler, clamp(uvPrior, uvLo, uvHi), 0.0).g;
  let drift = select(mix(before, clamp(miss.x, -2.0, 2.0), 0.25), 2.0, worst > 2.5);
  return Survey(vec4f(shift, min(worst, 2.0), drift), around);
}
`

const resolveWGSL = /* wgsl */ `
${sharedWGSL}
@group(1) @binding(0) var<uniform> temporal: TemporalFrame;
@group(1) @binding(1) var history: texture_2d<f32>;
@group(1) @binding(2) var gathered: texture_2d<f32>;
@group(1) @binding(3) var linearSampler: sampler;
@group(2) @binding(0) var past: texture_2d<f32>;
@group(2) @binding(1) var around: texture_2d<f32>;

struct Resolved {
  @location(0) color: vec4f,
  // how many samples the color holds, and its drift
  @location(1) gathered: vec2f,
}

fn fromLuma(c: vec4f) -> vec4f {
  return vec4f(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z, c.a);
}

// catmull-rom in five bilinear reads, so a moving image does not blur a little more every frame
fn historyAt(at: vec2f) -> vec4f {
  let size = temporal.size.zw;
  let middle = floor(at - 0.5) + 0.5;
  let f = at - middle;
  let w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
  let w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
  let w2 = f * (0.5 + f * (2.0 - 1.5 * f));
  let w3 = f * f * (-0.5 + 0.5 * f);
  let w12 = w1 + w2;
  let last = temporal.region.xy + temporal.region.zw - 0.5;
  let a = max(middle - 1.0, temporal.region.xy + 0.5) / size;
  let b = min(middle + w2 / w12, last) / size;
  let c = min(middle + 2.0, last) / size;
  let s0 = textureSampleLevel(history, linearSampler, vec2f(b.x, a.y), 0.0);
  let s1 = textureSampleLevel(history, linearSampler, vec2f(a.x, b.y), 0.0);
  let s2 = textureSampleLevel(history, linearSampler, b, 0.0);
  let s3 = textureSampleLevel(history, linearSampler, vec2f(c.x, b.y), 0.0);
  let s4 = textureSampleLevel(history, linearSampler, vec2f(b.x, c.y), 0.0);
  let sum =
    s0 * (w12.x * w0.y) +
    s1 * (w0.x * w12.y) +
    s2 * (w12.x * w12.y) +
    s3 * (w3.x * w12.y) +
    s4 * (w12.x * w3.y);
  // the filter overshoots at edges, which would pile up into outlines
  let corner = vec2i(middle);
  let maxCorner = vec2i(last);
  let c00 = textureLoad(history, corner, 0);
  let c10 = textureLoad(history, min(corner + vec2i(1, 0), maxCorner), 0);
  let c01 = textureLoad(history, min(corner + vec2i(0, 1), maxCorner), 0);
  let c11 = textureLoad(history, min(corner + vec2i(1, 1), maxCorner), 0);
  let least = min(min(c00, c10), min(c01, c11));
  let most = max(max(c00, c10), max(c01, c11));
  return clamp(sum / (w12.x * (w0.y + w12.y + w3.y) + (w0.x + w3.x) * w12.y), least, most);
}

// how tightly a display pixel picks its samples
const sharpness = 4.5;

@fragment fn temporalResolve(@builtin(position) at: vec4f) -> Resolved {
  let scale = temporal.region.zw / frame.region.zw;
  // this pixel's place in the shifted scene
  let point = frame.region.xy + (at.xy - temporal.region.xy) / scale + temporal.jitter;
  let base = clamp(vec2i(point), vec2i(frame.region.xy), vec2i(frame.region.xy + frame.region.zw) - 1);
  let back = textureLoad(past, base, 0);
  let near = textureLoad(around, base, 0);
  let speed = length(back.xy);
  let prior = at.xy + back.xy;
  var old = vec4f(0.0);
  var samples = 0.0;
  // an image that keeps changing keeps less
  let steady = 1.0 - smoothstep(0.3, 0.7, abs(back.w));
  let trust = 1.0 - smoothstep(0.8, 1.6, back.z);
  if (back.z >= 0.0 && all(prior >= temporal.region.xy) && all(prior < temporal.region.xy + temporal.region.zw)) {
    // what a frame adds to a pixel on average, so the memory is as many frames long at any scale
    let share = min(1.0, 3.14159 / (sharpness * scale.x * scale.y));
    if (speed < 0.01) {
      old = toLuma(textureLoad(history, vec2i(at.xy), 0));
      samples = min(textureLoad(gathered, vec2i(at.xy), 0).r, share * mix(6.0, 128.0, steady));
    } else {
      let inside = historyPixel(prior);
      old = toLuma(historyAt(inside));
      // a jump lands on whatever was drawn there, so it is soon forgotten
      samples = min(textureSampleLevel(gathered, linearSampler, inside / temporal.size.zw, 0.0).r,
        share * mix(mix(mix(6.0, 128.0, steady), mix(6.0, 20.0, steady), saturate(speed)), 2.0, saturate(speed / (0.06 * temporal.region.w))));
    }
    let off = abs(old.xyz - near.xyz) / max(near.w, 0.004);
    let excess = max(1.0, max(off.x, max(off.y, off.z)));
    old = vec4f(mix(near.xyz + (old.xyz - near.xyz) / excess, old.xyz, trust), old.w);
    samples = mix(min(samples, 0.5), samples, trust);
  }

  // with little to go on the samples are spread over the whole scene pixel
  let focus = mix(2.29 / (scale * scale), vec2f(sharpness), saturate(samples) * steady);
  let corner = vec2i(floor(point - 0.5));
  let low = vec2i(frame.region.xy);
  let high = low + vec2i(frame.region.zw) - 1;
  let p0 = clamp(corner, low, high);
  let p1 = clamp(corner + vec2i(1, 1), low, high);
  let t00 = textureLoad(source, p0, 0);
  let t10 = textureLoad(source, vec2i(p1.x, p0.y), 0);
  let t01 = textureLoad(source, vec2i(p0.x, p1.y), 0);
  let t11 = textureLoad(source, p1, 0);
  let d0 = (vec2f(corner) + 0.5 - point) * scale;
  let d1 = d0 + scale;
  let ex = exp(-focus.x * vec2f(d0.x * d0.x, d1.x * d1.x));
  let ey = exp(-focus.y * vec2f(d0.y * d0.y, d1.y * d1.y));
  let w00 = ex.x * ey.x;
  let w10 = ex.y * ey.x;
  let w01 = ex.x * ey.y;
  let w11 = ex.y * ey.y;
  let total = w00 + w10 + w01 + w11;
  let sum =
    toLuma(clamp(t00, vec4f(0.0), vec4f(1.0))) * w00 +
    toLuma(clamp(t10, vec4f(0.0), vec4f(1.0))) * w10 +
    toLuma(clamp(t01, vec4f(0.0), vec4f(1.0))) * w01 +
    toLuma(clamp(t11, vec4f(0.0), vec4f(1.0))) * w11;
  let color = sum / max(total, 1e-20);
  let now = min(total, 1.0);
  let fresh = select(1.0, now / (samples + now), samples > 0.0);
  return Resolved(max(fromLuma(mix(old, color, fresh)), vec4f(0.0)), vec2f(samples + now, back.w));
}
`

const presentWGSL = /* wgsl */ `
${temporalFrameWGSL}
@group(0) @binding(0) var<uniform> temporal: TemporalFrame;
@group(0) @binding(1) var history: texture_2d<f32>;

@vertex fn cover(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}

// sharpens as far as the four neighbours allow without a halo, as in AMD's RCAS
@fragment fn temporalPresent(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = vec2i(position.xy);
  let center = textureLoad(history, pixel, 0);
  var color = center.rgb;
  let upscale = saturate(2.0 - 2.0 * temporal.size.x / temporal.size.z);
  if (upscale > 0.0) {
    let low = vec2i(temporal.region.xy);
    let high = low + vec2i(temporal.region.zw) - 1;
    let n = textureLoad(history, clamp(pixel + vec2i(0, -1), low, high), 0).rgb;
    let s = textureLoad(history, clamp(pixel + vec2i(0, 1), low, high), 0).rgb;
    let w = textureLoad(history, clamp(pixel + vec2i(-1, 0), low, high), 0).rgb;
    let e = textureLoad(history, clamp(pixel + vec2i(1, 0), low, high), 0).rgb;
    let least = min(min(n, s), min(w, e));
    let most = max(max(n, s), max(w, e));
    let lobes = max(-least / max(4.0 * most, vec3f(1e-4)), (1.0 - most) / min(4.0 * least - 4.0, vec3f(-1e-4)));
    let lobe = clamp(max(lobes.r, max(lobes.g, lobes.b)), -0.1875, 0.0) * upscale * 0.5;
    color = (color + lobe * (n + s + w + e)) / (1.0 + 4.0 * lobe);
  }
  if (temporal.grain.y != 0.0) {
    let cell = floor(position.xy / max(0.5, temporal.grain.z));
    let random = fract(sin(dot(cell, vec2f(12.9898, 78.233)) + floor(temporal.grain.w * 60.0)) * 43758.5453) - 0.5;
    color += random * temporal.grain.y * center.a;
  }
  return vec4f(color, center.a);
}
`

/** gathers jittered frames into an image at display size */
export async function temporalGpu(
  device: GPUDevice,
  effects: EffectGpu,
  movement: Awaited<ReturnType<typeof motionGpu>>['input'],
  format: GPUTextureFormat,
) {
  const visibility = GPUShaderStage.FRAGMENT
  const input = device.createBindGroupLayout({
    entries: [
      { binding: 0, visibility, buffer: {} },
      { binding: 1, visibility, texture: {} },
      { binding: 2, visibility, texture: {} },
      { binding: 3, visibility, sampler: {} },
    ],
  })
  const surveyed = device.createBindGroupLayout({
    entries: [
      { binding: 0, visibility, texture: {} },
      { binding: 1, visibility, texture: {} },
    ],
  })
  const module = device.createShaderModule({ code: presentWGSL })
  const [survey, resolve, present] = await Promise.all([
    effects.postPipeline(
      'temporalSurvey',
      surveyWGSL,
      [movement, input],
      ['rgba16float', 'rgba16float'],
    ),
    effects.postPipeline(
      'temporalResolve',
      resolveWGSL,
      [input, surveyed],
      ['rgba16float', 'rg16float'],
    ),
    device.createRenderPipelineAsync({
      layout: device.createPipelineLayout({ bindGroupLayouts: [input] }),
      vertex: { module, entryPoint: 'cover' },
      fragment: { module, entryPoint: 'temporalPresent', targets: [{ format }] },
    }),
  ])
  return {
    input,
    surveyed,
    survey,
    resolve,
    present,
    sampler: device.createSampler({ magFilter: 'linear', minFilter: 'linear' }),
  }
}

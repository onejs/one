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
  let t = 0.25 * (c.r + c.b);
  let hg = 0.5 * c.g;
  return vec4f(t + hg, 0.5 * (c.r - c.b), hg - t, c.a);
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
  let x0 = max(base.x - 1, low.x);
  let x1 = clamp(base.x, low.x, high.x);
  let x2 = min(base.x + 1, high.x);
  let y0 = max(base.y - 1, low.y);
  let y1 = clamp(base.y, low.y, high.y);
  let y2 = min(base.y + 1, high.y);

  // batch all 9 scalar depth loads first so movement and prior UV compute ahead of history reads
  let d00 = textureLoad(depth, vec2i(x0, y0), 0);
  let d10 = textureLoad(depth, vec2i(x1, y0), 0);
  let d20 = textureLoad(depth, vec2i(x2, y0), 0);
  let d01 = textureLoad(depth, vec2i(x0, y1), 0);
  let d11 = textureLoad(depth, vec2i(x1, y1), 0);
  let d21 = textureLoad(depth, vec2i(x2, y1), 0);
  let d02 = textureLoad(depth, vec2i(x0, y2), 0);
  let d12 = textureLoad(depth, vec2i(x1, y2), 0);
  let d22 = textureLoad(depth, vec2i(x2, y2), 0);
  var front = d00;
  var frontPixel = vec2i(x0, y0);
  if (d10 < front) { front = d10; frontPixel = vec2i(x1, y0); }
  if (d20 < front) { front = d20; frontPixel = vec2i(x2, y0); }
  if (d01 < front) { front = d01; frontPixel = vec2i(x0, y1); }
  if (d11 < front) { front = d11; frontPixel = vec2i(x1, y1); }
  if (d21 < front) { front = d21; frontPixel = vec2i(x2, y1); }
  if (d02 < front) { front = d02; frontPixel = vec2i(x0, y2); }
  if (d12 < front) { front = d12; frontPixel = vec2i(x1, y2); }
  if (d22 < front) { front = d22; frontPixel = vec2i(x2, y2); }

  // the nearest surface moves the pixel, so an edge keeps its smoothing while it travels
  let shift = moved(frontPixel, front) * vec2f(0.5, -0.5) * temporal.region.zw;
  let scale = temporal.region.zw / frame.region.zw;
  let prior = temporal.region.xy + (at.xy - temporal.jitter - frame.region.xy) * scale + shift;

  let s00 = textureLoad(source, vec2i(x0, y0), 0);
  let s10 = textureLoad(source, vec2i(x1, y0), 0);
  let s20 = textureLoad(source, vec2i(x2, y0), 0);
  let c00 = toLuma(saturate(s00));
  let c10 = toLuma(saturate(s10));
  let c20 = toLuma(saturate(s20));
  var mean = c00 + c10 + c20;
  var square = c00 * c00 + c10 * c10 + c20 * c20;
  let s01 = textureLoad(source, vec2i(x0, y1), 0);
  let s11 = textureLoad(source, vec2i(x1, y1), 0);
  let s21 = textureLoad(source, vec2i(x2, y1), 0);
  let c01 = toLuma(saturate(s01));
  let c11 = toLuma(saturate(s11));
  let c21 = toLuma(saturate(s21));
  mean += c01 + c11 + c21;
  square += c01 * c01 + c11 * c11 + c21 * c21;
  let s02 = textureLoad(source, vec2i(x0, y2), 0);
  let s12 = textureLoad(source, vec2i(x1, y2), 0);
  let s22 = textureLoad(source, vec2i(x2, y2), 0);
  let c02 = toLuma(saturate(s02));
  let c12 = toLuma(saturate(s12));
  let c22 = toLuma(saturate(s22));
  mean += c02 + c12 + c22;
  square += c02 * c02 + c12 * c12 + c22 * c22;

  mean *= (1.0 / 9.0);
  let spread = sqrt(max(square * (1.0 / 9.0) - mean * mean, vec4f(0.0)));
  let around = vec4f(mean.xyz, max(spread.x, max(spread.y, spread.z)));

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
  let ux0 = clamp(uvPrior.x - uvScale.x, uvLo.x, uvHi.x);
  let ux1 = clamp(uvPrior.x, uvLo.x, uvHi.x);
  let ux2 = clamp(uvPrior.x + uvScale.x, uvLo.x, uvHi.x);
  let uy0 = clamp(uvPrior.y - uvScale.y, uvLo.y, uvHi.y);
  let uy1 = clamp(uvPrior.y, uvLo.y, uvHi.y);
  let uy2 = clamp(uvPrior.y + uvScale.y, uvLo.y, uvHi.y);
  let before = textureSampleLevel(gathered, linearSampler, vec2f(ux1, uy1), 0.0).g;

  let h00 = textureSampleLevel(history, linearSampler, vec2f(ux0, uy0), 0.0);
  let h10 = textureSampleLevel(history, linearSampler, vec2f(ux1, uy0), 0.0);
  let h20 = textureSampleLevel(history, linearSampler, vec2f(ux2, uy0), 0.0);
  let g00 = toLuma(h00);
  let g10 = toLuma(h10);
  let g20 = toLuma(h20);
  var expected = g00 + g10 + g20;
  var expectedSquare = g00 * g00 + g10 * g10 + g20 * g20;
  let h01 = textureSampleLevel(history, linearSampler, vec2f(ux0, uy1), 0.0);
  let h11 = textureSampleLevel(history, linearSampler, vec2f(ux1, uy1), 0.0);
  let h21 = textureSampleLevel(history, linearSampler, vec2f(ux2, uy1), 0.0);
  let g01 = toLuma(h01);
  let g11 = toLuma(h11);
  let g21 = toLuma(h21);
  expected += g01 + g11 + g21;
  expectedSquare += g01 * g01 + g11 * g11 + g21 * g21;
  let h02 = textureSampleLevel(history, linearSampler, vec2f(ux0, uy2), 0.0);
  let h12 = textureSampleLevel(history, linearSampler, vec2f(ux1, uy2), 0.0);
  let h22 = textureSampleLevel(history, linearSampler, vec2f(ux2, uy2), 0.0);
  let g02 = toLuma(h02);
  let g12 = toLuma(h12);
  let g22 = toLuma(h22);
  expected += g02 + g12 + g22;
  expectedSquare += g02 * g02 + g12 * g12 + g22 * g22;

  let expectedMean = expected * (1.0 / 9.0);
  let texture = sqrt(max(expectedSquare * (1.0 / 9.0) - expectedMean * expectedMean, vec4f(0.0)));
  let miss = (mean - expectedMean) / (0.35 * max(texture, spread) + 0.01);
  let worst = max(max(abs(miss.x), abs(miss.y)), max(abs(miss.z), abs(miss.w)));
  // a sample that misses a thin line is wrong one way and then the other. a change stays on one side
  // and a large miss is something new, which counts at once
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
  let invSize = 1.0 / temporal.size.zw;
  let middle = floor(at - 0.5) + 0.5;
  let f = at - middle;
  let f2 = f * f;
  let w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
  let w3 = f2 * (-0.5 + 0.5 * f);
  let w2 = f * (0.5 + f * (2.0 - 1.5 * f));
  let w12 = 1.0 - w0 - w3;
  let last = temporal.region.xy + temporal.region.zw - 0.5;
  let a = max(middle - 1.0, temporal.region.xy + 0.5) * invSize;
  let b = min(middle + w2 / w12, last) * invSize;
  let c = min(middle + 2.0, last) * invSize;
  let corner = vec2i(middle);
  let maxCorner = vec2i(last);
  let cx1 = min(corner.x + 1, maxCorner.x);
  let cy1 = min(corner.y + 1, maxCorner.y);
  let s0 = textureSampleLevel(history, linearSampler, vec2f(b.x, a.y), 0.0);
  let s1 = textureSampleLevel(history, linearSampler, vec2f(a.x, b.y), 0.0);
  let s2 = textureSampleLevel(history, linearSampler, b, 0.0);
  let s3 = textureSampleLevel(history, linearSampler, vec2f(c.x, b.y), 0.0);
  let s4 = textureSampleLevel(history, linearSampler, vec2f(b.x, c.y), 0.0);
  // issue clamp corner loads in flight with the five bilinear samples
  let c00 = textureLoad(history, corner, 0);
  let c10 = textureLoad(history, vec2i(cx1, corner.y), 0);
  let c01 = textureLoad(history, vec2i(corner.x, cy1), 0);
  let c11 = textureLoad(history, vec2i(cx1, cy1), 0);
  let sum =
    s0 * (w12.x * w0.y) +
    s1 * (w0.x * w12.y) +
    s2 * (w12.x * w12.y) +
    s3 * (w3.x * w12.y) +
    s4 * (w12.x * w3.y);
  // the filter overshoots at edges, which would pile up into outlines
  let least = min(min(c00, c10), min(c01, c11));
  let most = max(max(c00, c10), max(c01, c11));
  return clamp(sum / (w12.x + w12.y - w12.x * w12.y), least, most);
}

// how tightly a display pixel picks its samples
const sharpness = 4.5;

@fragment fn temporalResolve(@builtin(position) at: vec4f) -> Resolved {
  let scale = temporal.region.zw / frame.region.zw;
  // this pixel's place in the shifted scene
  let point = frame.region.xy + (at.xy - temporal.region.xy) / scale + temporal.jitter;
  let low = vec2i(frame.region.xy);
  let high = low + vec2i(frame.region.zw) - 1;
  let base = clamp(vec2i(point), low, high);
  let back = textureLoad(past, base, 0);
  let near = textureLoad(around, base, 0);
  let speedSq = dot(back.xy, back.xy);
  let prior = at.xy + back.xy;
  var old = vec4f(0.0);
  var samples = 0.0;
  // an image that keeps changing keeps less
  let steady = 1.0 - smoothstep(0.3, 0.7, abs(back.w));
  let trust = 1.0 - smoothstep(0.8, 1.6, back.z);
  if (back.z >= 0.0 && all(prior >= temporal.region.xy) && all(prior < temporal.region.xy + temporal.region.zw)) {
    // what a frame adds to a pixel on average, so the memory is as many frames long at any scale
    let share = min(1.0, 3.14159 / (sharpness * scale.x * scale.y));
    if (speedSq < 0.0001) {
      old = toLuma(textureLoad(history, vec2i(at.xy), 0));
      samples = min(textureLoad(gathered, vec2i(at.xy), 0).r, share * mix(6.0, 128.0, steady));
    } else {
      let speed = sqrt(speedSq);
      let inside = historyPixel(prior);
      let g = textureSampleLevel(gathered, linearSampler, inside / temporal.size.zw, 0.0).r;
      old = toLuma(historyAt(inside));
      // a jump lands on whatever was drawn there, so it is soon forgotten
      samples = min(g,
        share * mix(mix(mix(6.0, 128.0, steady), mix(6.0, 20.0, steady), saturate(speed)), 2.0, saturate(speed / (0.06 * temporal.region.w))));
    }
    let off = abs(old.xyz - near.xyz) / max(near.w, 0.004);
    let excess = max(1.0, max(off.x, max(off.y, off.z)));
    old = vec4f(mix(near.xyz + (old.xyz - near.xyz) / excess, old.xyz, trust), old.w);
    samples = mix(min(samples, 0.5), samples, trust);
  }

  // with little to go on the samples are spread over the whole scene pixel
  let focus = mix(2.29 / (scale * scale), vec2f(sharpness), saturate(samples) * steady) * -1.44269504;
  let corner = vec2i(floor(point - 0.5));
  let p0 = clamp(corner, low, high);
  let p1 = clamp(corner + vec2i(1, 1), low, high);
  let t00 = textureLoad(source, p0, 0);
  let t10 = textureLoad(source, vec2i(p1.x, p0.y), 0);
  let t01 = textureLoad(source, vec2i(p0.x, p1.y), 0);
  let t11 = textureLoad(source, p1, 0);
  let d0 = (vec2f(corner) + 0.5 - point) * scale;
  let d1 = d0 + scale;
  let ex = exp2(focus.x * vec2f(d0.x * d0.x, d1.x * d1.x));
  let ey = exp2(focus.y * vec2f(d0.y * d0.y, d1.y * d1.y));
  let w00 = ex.x * ey.x;
  let w10 = ex.y * ey.x;
  let w01 = ex.x * ey.y;
  let w11 = ex.y * ey.y;
  let total = w00 + w10 + w01 + w11;
  let sum =
    toLuma(saturate(t00)) * w00 +
    toLuma(saturate(t10)) * w10 +
    toLuma(saturate(t01)) * w01 +
    toLuma(saturate(t11)) * w11;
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

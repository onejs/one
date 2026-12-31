import { hdrFormat } from './post'
import { viewPointWGSL } from './screenDepth'
import { billboardBit, entityIndexMask } from './visibility'
import type { EffectGpu } from './effectGpu'
import type { ResolvedQuality } from './quality'

// published engines have no jitter in this uniform, and only 'taa' moves the camera by it
const motionFrameWGSL = (jittered: boolean) => /* wgsl */ `
struct MotionFrame { previousViewProjection: mat4x4f, ${jittered ? 'jitter: vec4f' : ''} }
fn cameraJitter() -> vec2f { return ${jittered ? 'motion.jitter.xy' : 'vec2f(0.0)'}; }`

const motionVertexWGSL = (jittered: boolean) => /* wgsl */ `
${motionFrameWGSL(jittered)}
@group(3) @binding(0) var<uniform> motion: MotionFrame;
@group(3) @binding(1) var<storage, read> previousPose: array<f32>;
@group(3) @binding(2) var<storage, read> entityIds: array<u32>;

struct MotionVertex {
  @builtin(position) clip: vec4f,
  @location(0) previousClip: vec4f,
  @location(1) steadyClip: vec4f,
}

@vertex fn motionVertex(in: VertexIn, @builtin(instance_index) instance: u32) -> MotionVertex {
  let v = geometryVertex(in, instance);
  let entity = v.entityFlags & ${entityIndexMask}u;
  let capacity = u32(frame.renderParams.y);
  let p = entity * 3u;
  let r = capacity * 3u + entity * 4u;
  let s = capacity * 7u + p;
  let previousScale = vec3f(previousPose[s], previousPose[s + 1u], previousPose[s + 2u]);
  var prior = v.world;
  if (entityIds[entity] == bitcast<u32>(previousPose[capacity * 12u + entity]) && all(abs(previousScale) > vec3f(0.00001))) {
    let currentScale = vec3At(capacity * 7u, entity);
    let safeScale = select(vec3f(1.0), currentScale, abs(currentScale) > vec3f(0.00001));
    let previousPosition = vec3f(previousPose[p], previousPose[p + 1u], previousPose[p + 2u]);
    let offset = v.world - vec3At(0u, entity);
    if ((v.entityFlags & ${billboardBit}u) != 0u) {
      let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
      let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
      let facing = mat3x3f(right, up, cross(right, up));
      prior = previousPosition + facing * ((transpose(facing) * offset) * previousScale / safeScale);
    } else {
      let rotation = vec4At(capacity * 3u, entity);
      let unrotated = rotate(vec4f(-rotation.xyz, rotation.w), offset);
      let oldRotation = vec4f(previousPose[r], previousPose[r + 1u], previousPose[r + 2u], previousPose[r + 3u]);
      prior = previousPosition + rotate(oldRotation, unrotated * previousScale / safeScale);
    }
  }
  return MotionVertex(v.clip, motion.previousViewProjection * vec4f(prior, 1.0),
    vec4f(v.clip.xy - cameraJitter() * v.clip.w, v.clip.zw));
}

// the movement itself, because a half float holds a position to a quarter of a pixel only
@fragment fn motionVector(in: MotionVertex) -> @location(0) vec4f {
  if (in.previousClip.w <= 0.00001) { return vec4f(0.0, 0.0, 0.0, 1.0); }
  let shift = in.previousClip.xy / in.previousClip.w - in.steadyClip.xy / in.steadyClip.w;
  // alpha clears to one; hardware MSAA resolve averages moving coverage into z.
  return vec4f(clamp(shift, vec2f(-4.0), vec2f(4.0)), 1.0, 1.0);
}
`

const motionBlurWGSL = (jittered: boolean) => /* wgsl */ `
${motionFrameWGSL(jittered)}
@group(1) @binding(0) var<uniform> motion: MotionFrame;
@group(1) @binding(1) var movement: texture_2d<f32>;

${viewPointWGSL}

fn cameraShift(ndc: vec2f, depthValue: f32) -> vec2f {
  let z = vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w);
  let view = viewPoint(ndc, depthValue, frame.timeWeight, z, frame.params.z > 0.0);
  let world = frame.eye.xyz + view.x * frame.right.xyz + view.y * frame.up.xyz + view.z * frame.forward.xyz;
  let clip = motion.previousViewProjection * vec4f(world, 1.0);
  if (clip.w <= 0.00001) { return vec2f(0.0); }
  return clip.xy / clip.w + cameraJitter() - ndc;
}

fn motionVectorAt(pixel: vec2f, depthValue: f32, hit: vec4f) -> vec2f {
  let viewport = frame.region.zw;
  let uv = (pixel - frame.region.xy) / viewport;
  let ndc = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  var shift = hit.xy;
  if (hit.z < 1.0) {
    shift += (1.0 - hit.z) * cameraShift(ndc, depthValue);
  }
  let velocity = shift * viewport * vec2f(0.5, -0.5) * frame.params.w;
  let limit = min(24.0, 0.05 * min(viewport.x, viewport.y));
  return velocity * min(1.0, limit / max(length(velocity), 0.001));
}

fn tapVisible(
  at: vec2i,
  depthValue: f32,
  depthSpan: f32,
  velocity: vec2f,
  radius: f32,
  centerDynamic: bool,
  velScale: vec2f,
) -> f32 {
  let m = textureLoad(movement, at, 0);
  if (m.z > 0.0) {
    // static scenery never smears dynamic foreground actors (player kart, flying sparks, pins)
    // along the camera's background velocity, including all 4 MSAA border samples.
    if (!centerDynamic) { return 0.0; }
    let actorVel = (m.xy / m.z) * velScale;
    return 1.0 - smoothstep(radius * 0.25, radius * 0.55, length(actorVel - velocity));
  }
  if (centerDynamic) {
    let d = textureLoad(depth, at, 0);
    return 1.0 - smoothstep(0.0, depthSpan, max(0.0, depthValue - d));
  }
  return 1.0;
}

@fragment fn motionBlur(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let xy = position.xy;
  let pixel = vec2i(xy);
  let lo = frame.region.xy;
  let hi = lo + frame.region.zw - 1.0;
  let center = textureLoad(source, pixel, 0);
  if (any(xy < lo) || any(xy >= lo + frame.region.zw)) { return center; }
  let depthValue = textureLoad(depth, pixel, 0);
  let hit = textureLoad(movement, pixel, 0);
  let velocity = motionVectorAt(xy, depthValue, hit);
  let radius = length(velocity);
  if (radius < 1.0) { return center; }
  // symmetric centered shutter with <= 2 px max tap spacing avoids both one-sided ghosting
  // and comb aliasing without adding noise jitter on 4x MSAA displays.
  let pairs = min(6u, max(1u, u32(ceil(radius * 0.5))));
  let step = 0.5 / f32(pairs);
  let stepVel = velocity * step;
  var sum = center;
  var weight = 1.0;
  if (hit.z <= 0.0) {
    // static scenery taps need only movement.z == 0; issue color and movement loads together
    var delta = stepVel;
    var falloff = 1.0 - step;
    for (var i = 1u; i <= pairs; i++) {
      let pA = vec2i(clamp(xy + delta, lo, hi));
      let pB = vec2i(clamp(xy - delta, lo, hi));
      let mA = textureLoad(movement, pA, 0).z;
      let mB = textureLoad(movement, pB, 0).z;
      let cA = textureLoad(source, pA, 0);
      let cB = textureLoad(source, pB, 0);
      let wA = select(0.0, falloff, mA <= 0.0);
      let wB = select(0.0, falloff, mB <= 0.0);
      sum += wA * cA + wB * cB;
      weight += wA + wB;
      delta += stepVel;
      falloff -= step;
    }
  } else {
    let depthSpan = max(0.0001, (1.0 - depthValue) * 0.2);
    let velScale = frame.region.zw * vec2f(0.5, -0.5) * frame.params.w;
    var delta = stepVel;
    var falloff = 1.0 - step;
    for (var i = 1u; i <= pairs; i++) {
      let pA = vec2i(clamp(xy + delta, lo, hi));
      let pB = vec2i(clamp(xy - delta, lo, hi));
      let wA = falloff * tapVisible(pA, depthValue, depthSpan, velocity, radius, true, velScale);
      let wB = falloff * tapVisible(pB, depthValue, depthSpan, velocity, radius, true, velScale);
      if (wA > 0.0) {
        sum += wA * textureLoad(source, pA, 0);
        weight += wA;
      }
      if (wB > 0.0) {
        sum += wB * textureLoad(source, pB, 0);
        weight += wB;
      }
      delta += stepVel;
      falloff -= step;
    }
  }
  return sum / weight;
}
`

export async function motionGpu(
  device: GPUDevice,
  effects: EffectGpu,
  quality: ResolvedQuality,
) {
  const jittered = quality.antialias === 'taa'
  const vertices = device.createBindGroupLayout({
    entries: [
      { binding: 0, visibility: GPUShaderStage.VERTEX, buffer: { type: 'uniform' } },
      {
        binding: 1,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
      {
        binding: 2,
        visibility: GPUShaderStage.VERTEX,
        buffer: { type: 'read-only-storage' },
      },
    ],
  })
  const empty = device.createBindGroupLayout({ entries: [] })
  const input = device.createBindGroupLayout({
    entries: [
      { binding: 0, visibility: GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } },
      {
        binding: 1,
        visibility: GPUShaderStage.FRAGMENT,
        texture: { sampleType: 'float' },
      },
    ],
  })
  const blur = await effects.postPipeline('motionBlur', motionBlurWGSL(jittered), [input])
  return {
    blur,
    input,
    vertices,
    empty,
    vertexWGSL: motionVertexWGSL(jittered),
    material(
      module: GPUShaderModule,
      layout: GPUPipelineLayout,
      buffers: GPUVertexState['buffers'],
      doubleSided: boolean,
      samples: number,
    ): GPURenderPipelineDescriptor {
      return {
        layout,
        vertex: { module, entryPoint: 'motionVertex', buffers },
        fragment: {
          module,
          entryPoint: 'motionVector',
          targets: [{ format: hdrFormat }],
        },
        primitive: { topology: 'triangle-list', cullMode: doubleSided ? 'none' : 'back' },
        depthStencil: {
          format: 'depth32float',
          depthWriteEnabled: false,
          depthCompare: 'equal',
        },
        multisample: { count: samples },
      }
    },
  }
}

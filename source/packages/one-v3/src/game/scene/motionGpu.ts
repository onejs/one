import { hdrFormat } from './post'
import { viewPointWGSL } from './screenDepth'
import { unrollLoops } from './unrollLoops'
import { billboardBit, entityIndexMask } from './visibility'
import type { EffectGpu } from './effectGpu'
import type { ResolvedQuality } from './quality'

// published engines have no jitter in this uniform, and only 'taa' moves the camera by it
const motionFrameWGSL = (jittered: boolean) => /* wgsl */ `
struct MotionFrame { previousViewProjection: mat4x4f, ${jittered ? 'jitter: vec4f' : ''} }
fn cameraJitter() -> vec2f { return ${jittered ? 'motion.jitter.xy' : 'vec2f(0.0)'}; }`

const motionVertexWGSL = (jittered: boolean, samples: number) => /* wgsl */ `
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
@fragment fn motionVector(in: MotionVertex${samples > 1 ? ', @builtin(sample_index) sampleId: u32' : ''}) -> @location(0) vec4f {
  if (in.previousClip.w <= 0.00001) { return vec4f(0.0, 0.0, 0.0, 1.0); }
  let shift = in.previousClip.xy / in.previousClip.w - in.steadyClip.xy / in.steadyClip.w;
  // alpha clears to one. the resolve averages one distinct bit per moving sample.
  return vec4f(clamp(shift, vec2f(-4.0), vec2f(4.0)), 1.0, ${samples > 1 ? '1.0 + f32(1u << sampleId)' : '1.0'});
}
`

const motionBlurWGSL = (jittered: boolean, samples: number) => /* wgsl */ `
${motionFrameWGSL(jittered)}
@group(1) @binding(0) var<uniform> motion: MotionFrame;
@group(1) @binding(1) var movement: texture_2d<f32>;

${viewPointWGSL}

fn boundedPixel(pixel: vec2f) -> vec2i {
  return vec2i(clamp(pixel, frame.region.xy, frame.region.xy + frame.region.zw - 1.0));
}

fn cameraShift(ndc: vec2f, depthValue: f32) -> vec2f {
  let z = vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w);
  let view = viewPoint(ndc, depthValue, frame.timeWeight, z, frame.params.z > 0.0);
  let world = frame.eye.xyz + view.x * frame.right.xyz + view.y * frame.up.xyz + view.z * frame.forward.xyz;
  let clip = motion.previousViewProjection * vec4f(world, 1.0);
  if (clip.w <= 0.00001) { return vec2f(0.0); }
  return clip.xy / clip.w + cameraJitter() - ndc;
}

fn motionVectorAt(pixel: vec2f, depthValue: f32) -> vec2f {
  let hit = textureLoad(movement, boundedPixel(pixel), 0);
  let viewport = frame.region.zw;
  let uv = (pixel - frame.region.xy) / viewport;
  let ndc = uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  var shift = hit.xy;
  if (hit.z < 1.0) {
    ${
      samples > 1
        ? `
    let mask = u32((hit.w - 1.0) * 4.0);
    let at = boundedPixel(pixel);
    let depths = vec4f(depthValue, textureLoad(depth, at, 1), textureLoad(depth, at, 2), textureLoad(depth, at, 3));
    if (all(depths == depths.xxxx)) {
      shift += (1.0 - hit.z) * cameraShift(ndc, depthValue);
    } else {
      var coverage = hit.z;
      for (var i = 0u; i < 4u; i++) {
        if ((mask & (1u << i)) == 0u && depths[i] < 1.0) {
          shift += 0.25 * cameraShift(ndc, depths[i]);
          coverage += 0.25;
        }
      }
      shift /= max(coverage, 0.25);
    }`
        : 'shift = cameraShift(ndc, depthValue);'
    }
  }
  let velocity = shift * viewport * vec2f(0.5, -0.5) * frame.params.w;
  let limit = min(32.0, 0.06 * min(viewport.x, viewport.y));
  return velocity * min(1.0, limit / max(length(velocity), 0.001));
}

@fragment fn motionBlur(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let xy = position.xy;
  let pixel = vec2i(xy);
  let center = textureLoad(source, pixel, 0);
  if (any(xy < frame.region.xy) || any(xy >= frame.region.xy + frame.region.zw)) { return center; }
  let depthValue = textureLoad(depth, pixel, 0);
  let velocity = motionVectorAt(xy, depthValue);
  let radius = length(velocity);
  if (radius < 0.75) { return center; }
  let taps = min(12u, u32(ceil(radius)));
  var sum = center;
  var weight = 1.0;
  for (var i = 1u; i <= taps; i++) {
    let t = f32(i) / f32(taps + 1u);
    let at = boundedPixel(xy + velocity * t);
    let sampleDepth = textureLoad(depth, at, 0);
    let visible = 1.0 - smoothstep(0.0, max(0.0001, (1.0 - depthValue) * 0.2), abs(sampleDepth - depthValue));
    let contribution = (1.0 - t * 0.5) * visible;
    sum += contribution * textureLoad(source, at, 0);
    weight += contribution;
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
  const blur = await effects.postPipeline(
    'motionBlur',
    motionBlurWGSL(jittered, quality.msaa),
    [input],
  )
  return {
    blur,
    input,
    vertices,
    material(
      code: string,
      scene: GPUBindGroupLayout,
      batch: GPUBindGroupLayout,
      buffers: GPUVertexState['buffers'],
      doubleSided: boolean,
      samples: number,
    ): GPURenderPipelineDescriptor {
      const module = device.createShaderModule({
        code: unrollLoops(code + motionVertexWGSL(jittered, samples)),
      })
      return {
        layout: device.createPipelineLayout({
          bindGroupLayouts: [scene, batch, empty, vertices],
        }),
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

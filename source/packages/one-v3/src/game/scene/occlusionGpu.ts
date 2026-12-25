import { entityIndexMask, freshInstanceBit } from './visibility'

const frameWGSL = /* wgsl */ `
struct Occlusion {
  // last frame's camera
  viewProjection: mat4x4f,
  eye: vec3f,
  // how far the camera moved since, in pixels at a distance of 1
  drift: f32,
  // the camera's part of the depth image, in pixels
  region: vec4f,
  cells: vec2u,
  count: u32,
  capacity: u32,
  // 0 puts every candidate back into the main pass
  enabled: u32,
}
@group(0) @binding(0) var<uniform> frame: Occlusion;
const cell = 16u;
const blockCells = 8u;
fn blocks() -> vec2u { return (frame.cells + blockCells - 1u) / blockCells; }
`

const occludersWGSL = (msaa: boolean) => /* wgsl */ `
${frameWGSL}
@group(0) @binding(1) var depth: ${msaa ? 'texture_depth_multisampled_2d' : 'texture_depth_2d'};
// the farthest depth of every cell, then of every block of cells
@group(0) @binding(2) var<storage, read_write> farthest: array<f32>;

@compute @workgroup_size(8, 8) fn cells(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= frame.cells)) { return; }
  let low = vec2u(frame.region.xy) + id.xy * cell;
  let last = vec2u(frame.region.xy + frame.region.zw) - 1u;
  var far = 0.0;
  for (var y = 0u; y < cell; y++) {
    for (var x = 0u; x < cell; x++) {
      far = max(far, textureLoad(depth, min(low + vec2u(x, y), last), 0));
    }
  }
  farthest[id.y * frame.cells.x + id.x] = far;
}

@compute @workgroup_size(8, 8) fn gather(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= blocks())) { return; }
  var far = 0.0;
  for (var y = 0u; y < blockCells; y++) {
    for (var x = 0u; x < blockCells; x++) {
      let at = min(id.xy * blockCells + vec2u(x, y), frame.cells - 1u);
      far = max(far, farthest[at.y * frame.cells.x + at.x]);
    }
  }
  farthest[frame.cells.x * frame.cells.y + id.y * blocks().x + id.x] = far;
}
`

const hideWGSL = /* wgsl */ `
${frameWGSL}
struct Candidate {
  instance: u32,
  batch: u32,
  offset: u32,
  order: u32,
  passes: u32,
  radius: f32,
  layers: u32,
}
@group(0) @binding(1) var<storage, read_write> candidates: array<Candidate>;
@group(0) @binding(2) var<storage, read> current: array<f32>;
@group(0) @binding(3) var<storage, read> previous: array<f32>;
@group(0) @binding(4) var<storage, read> farthest: array<f32>;

fn hidden(item: Candidate) -> bool {
  if (frame.enabled == 0u || item.radius < 0.0 || (item.instance & ${freshInstanceBit}u) != 0u) { return false; }
  let p = (item.instance & ${entityIndexMask}u) * 3u;
  let s = frame.capacity * 7u + p;
  let was = vec3f(previous[p], previous[p + 1u], previous[p + 2u]);
  let now = vec3f(current[p], current[p + 1u], current[p + 2u]);
  let scale = max(abs(vec3f(previous[s], previous[s + 1u], previous[s + 2u])), abs(vec3f(current[s], current[s + 1u], current[s + 2u])));
  let center = (was + now) * 0.5;
  // a box around both ends of its move
  let reach = item.radius * max(scale.x, max(scale.y, scale.z)) + distance(was, now) * 0.5;
  var low = vec2f(1e9);
  var high = vec2f(-1e9);
  var nearest = 1.0;
  for (var i = 0u; i < 8u; i++) {
    let corner = center + reach * (vec3f(vec3u(i, i >> 1u, i >> 2u) & vec3u(1u)) * 2.0 - 1.0);
    let clip = frame.viewProjection * vec4f(corner, 1.0);
    if (clip.w <= 0.0001 || clip.z <= 0.0) { return false; }
    let at = (clip.xy / clip.w * vec2f(0.5, -0.5) + 0.5) * frame.region.zw;
    low = min(low, at);
    high = max(high, at);
    nearest = min(nearest, clip.z / clip.w);
  }
  // what a moving camera or occluder may uncover before the next frame
  let margin = 8.0 + 8.0 * frame.drift / max(distance(center, frame.eye) - reach, 0.1);
  low -= margin;
  high += margin;
  if (any(low < vec2f(0.0)) || any(high >= frame.region.zw)) { return false; }
  var first = vec2u(low) / cell;
  var end = vec2u(high) / cell;
  var start = 0u;
  var width = frame.cells.x;
  if (any(end - first >= vec2u(5u))) {
    first /= blockCells;
    end /= blockCells;
    if (any(end - first >= vec2u(5u))) { return false; }
    start = frame.cells.x * frame.cells.y;
    width = blocks().x;
  }
  for (var y = first.y; y <= end.y; y++) {
    for (var x = first.x; x <= end.x; x++) {
      if (nearest <= farthest[start + y * width + x]) { return false; }
    }
  }
  return true;
}

// the culler reads bit 0 for the main pass. bit 7 marks what may be taken out of it
@compute @workgroup_size(64) fn hide(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= frame.count) { return; }
  let item = candidates[id.x];
  if ((item.passes & 128u) == 0u) { return; }
  candidates[id.x].passes = select(item.passes | 1u, item.passes & ~1u, hidden(item));
}
`

/** takes objects behind other objects out of the main pass, by the depth of the frame before */
export async function occlusionGpu(device: GPUDevice, msaa: boolean) {
  const visibility = GPUShaderStage.COMPUTE
  const storage = (binding: number, type: GPUBufferBindingType) => ({
    binding,
    visibility,
    buffer: { type },
  })
  const pipeline = (layout: GPUBindGroupLayout, code: string, entryPoint: string) =>
    device.createComputePipelineAsync({
      layout: device.createPipelineLayout({ bindGroupLayouts: [layout] }),
      compute: { module: device.createShaderModule({ code }), entryPoint },
    })
  const occluders = device.createBindGroupLayout({
    entries: [
      storage(0, 'uniform'),
      { binding: 1, visibility, texture: { sampleType: 'depth', multisampled: msaa } },
      storage(2, 'storage'),
    ],
  })
  const candidates = device.createBindGroupLayout({
    entries: [
      storage(0, 'uniform'),
      storage(1, 'storage'),
      storage(2, 'read-only-storage'),
      storage(3, 'read-only-storage'),
      storage(4, 'read-only-storage'),
    ],
  })
  const depthCode = occludersWGSL(msaa)
  const [cells, gather, hide] = await Promise.all([
    pipeline(occluders, depthCode, 'cells'),
    pipeline(occluders, depthCode, 'gather'),
    pipeline(candidates, hideWGSL, 'hide'),
  ])
  return { cells, gather, hide }
}

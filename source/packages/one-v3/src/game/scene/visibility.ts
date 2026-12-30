export const entityIndexMask = 0xfffff
export const noShadowReceiveBit = 0x20000000
export const freshInstanceBit = 0x40000000
export const billboardBit = 0x80000000

export const visibilityShader = /* wgsl */ `
struct Candidate {
  instance: u32,
  batch: u32,
  offset: u32,
  order: u32,
  passes: u32,
  radius: f32,
  layers: u32,
}

struct IndirectDraw {
  indices: u32,
  instances: atomic<u32>,
  firstIndex: u32,
  baseVertex: i32,
  firstInstance: u32,
}

struct Frame {
  planes: array<vec4f, 6>,
  alpha: f32,
  mirrorHeight: f32,
  count: u32,
  capacity: u32,
  viewIndex: u32,
  layers: u32,
}

@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<storage, read> candidates: array<Candidate>;
@group(0) @binding(2) var<storage, read> current: array<f32>;
@group(0) @binding(3) var<storage, read> previous: array<f32>;
@group(0) @binding(4) var<storage, read_write> transforms: array<f32>;
@group(0) @binding(5) var<storage, read_write> instances: array<u32>;
@group(0) @binding(6) var<storage, read_write> draws: array<IndirectDraw>;
@group(0) @binding(7) var<storage, read> orders: array<u32>;

// published engines have no levels and no room for this in Frame, so it follows the orders
fn measure() -> vec4f {
  let at = arrayLength(&orders) - 4u;
  return bitcast<vec4f>(vec4u(orders[at], orders[at + 1u], orders[at + 2u], orders[at + 3u]));
}

fn axis(i: u32, alpha: f32) -> f32 {
  return mix(previous[i], current[i], alpha);
}

fn visible(position: vec3f, radius: f32) -> bool {
  for (var plane = 0u; plane < 6u; plane++) {
    if (dot(frame.planes[plane], vec4f(position, 1.0)) < -radius) { return false; }
  }
  return true;
}

@compute @workgroup_size(64) fn cull(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= frame.count) { return; }
  let item = candidates[id.x];
  let live = (item.passes & (1u << frame.viewIndex)) != 0u && (item.layers & frame.layers) != 0u;
  if (frame.viewIndex != 0u && (!live || (frame.viewIndex >= 3u && (item.passes & (4095u << 8u)) != 0u))) { return; }
  let e = item.instance & ${entityIndexMask}u;
  let flags = item.instance & ${billboardBit + freshInstanceBit + noShadowReceiveBit}u;
  let mixAmount = select(frame.alpha, 1.0, (flags & ${freshInstanceBit}u) != 0u);
  let p = e * 3u;
  let s = frame.capacity * 7u + p;
  let position = vec3f(axis(p, mixAmount), axis(p + 1u, mixAmount), axis(p + 2u, mixAmount));
  let scale = vec3f(axis(s, mixAmount), axis(s + 1u, mixAmount), axis(s + 2u, mixAmount));
  if (frame.viewIndex == 0u) {
    let r = frame.capacity * 3u + e * 4u;
    let oldRotation = vec4f(previous[r], previous[r + 1u], previous[r + 2u], previous[r + 3u]);
    let newRotation = vec4f(current[r], current[r + 1u], current[r + 2u], current[r + 3u]);
    let signedRotation = oldRotation * select(1.0, -1.0, dot(oldRotation, newRotation) < 0.0);
    let rotation = normalize(mix(signedRotation, newRotation, mixAmount));
    transforms[p] = position.x;
    transforms[p + 1u] = position.y;
    transforms[p + 2u] = position.z;
    transforms[r] = rotation.x;
    transforms[r + 1u] = rotation.y;
    transforms[r + 2u] = rotation.z;
    transforms[r + 3u] = rotation.w;
    transforms[s] = scale.x;
    transforms[s + 1u] = scale.y;
    transforms[s + 2u] = scale.z;
    transforms[frame.capacity * 10u + e * 2u] = f32(item.layers & 65535u);
    transforms[frame.capacity * 10u + e * 2u + 1u] = f32(item.layers >> 16u);
  }
  if (!live) { return; }
  let entry = e | (flags & ${billboardBit + noShadowReceiveBit}u);
  if (frame.viewIndex == 0u && item.order != 0xffffffffu) {
    var order = item.order;
    if (frame.layers != 0xffffffffu) { order = orders[id.x]; }
    instances[item.offset + order] = entry;
    return;
  }
  let bounds = abs(scale);
  let radius = item.radius * max(bounds.x, max(bounds.y, bounds.z));
  // one level of a mesh draws between two shares of the view's height.
  // far shadow cascades and atlas tiles use the coarsest level while near shadows keep camera detail.
  let sizes = item.passes >> 8u;
  if (sizes != 0u) {
    var size = 0u;
    if (frame.viewIndex < 3u) {
      let seen = measure();
      let reach = select(distance(position, seen.xyz), -1.0, seen.w < 0.0);
      size = u32(clamp(abs(radius) * seen.w / reach, 0.0, 1.0) * 4095.0);
    }
    let upper = sizes >> 12u;
    if (size < (sizes & 4095u) || (upper != 4095u && size >= upper)) { return; }
  }
  let reflected = vec3f(position.x, 2.0 * frame.mirrorHeight - position.y, position.z);
  let center = select(position, reflected, frame.viewIndex == 1u);
  if (item.radius >= 0.0 && !visible(center, radius)) { return; }
  let index = atomicAdd(&draws[item.batch].instances, 1u);
  instances[item.offset + index] = entry;
}
`

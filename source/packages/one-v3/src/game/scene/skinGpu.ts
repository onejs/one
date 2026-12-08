import type { Geometry } from './components'

export const skinBinding = 34
export const skinVertexLayout: GPUVertexBufferLayout = {
  arrayStride: 24,
  attributes: [
    { shaderLocation: 7, offset: 0, format: 'uint16x4' },
    { shaderLocation: 8, offset: 8, format: 'float32x4' },
  ],
}

export const skinInputs = '@location(7) joints: vec4u, @location(8) weights: vec4f,'
export const skinShader = /* wgsl */ `
@group(1) @binding(${skinBinding}) var<storage, read> jointPalette: array<vec4f>;

struct DeformedVertex { position: vec3f, normal: vec3f }

fn skinVertex(in: VertexIn, instance: u32) -> DeformedVertex {
  let entity = instanceEntry(instance) & 0xfffffu;
  if (entity >= bitcast<u32>(jointPalette[0].x)) {
    return DeformedVertex(in.position, in.normal);
  }
  let pair = bitcast<vec4u>(jointPalette[1u + entity / 2u]);
  let lane = (entity & 1u) * 2u;
  let start = pair[lane];
  let count = pair[lane + 1u];
  var transform: mat4x4f;
  var total = 0.0;
  for (var i = 0u; i < 4u; i++) {
    let j = in.joints[i];
    let w = in.weights[i];
    if (j < count && w > 0.0) {
      let m = start + j * 4u;
      transform += w * mat4x4f(jointPalette[m], jointPalette[m + 1u], jointPalette[m + 2u], jointPalette[m + 3u]);
      total += w;
    }
  }
  if (total == 0.0) { return DeformedVertex(in.position, in.normal); }
  let x = transform[0].xyz;
  let y = transform[1].xyz;
  let z = transform[2].xyz;
  let cofactors = mat3x3f(cross(y, z), cross(z, x), cross(x, y));
  let direction = (cofactors * in.normal) * sign(dot(x, cofactors[0]));
  let normal = select(in.normal, normalize(direction), dot(direction, direction) > 0.0);
  return DeformedVertex((transform * vec4f(in.position, 1.0)).xyz / total, normal);
}
`

export function skinBuffer(
  device: GPUDevice,
  skin: NonNullable<Geometry['skin']>,
  count: number,
) {
  const { joints, weights } = skin
  if (
    joints.length !== count * 4 ||
    weights.length !== count * 4 ||
    weights.some((w) => !Number.isFinite(w) || w < 0)
  )
    throw new RangeError('invalid skinned mesh attributes')

  const bytes = new ArrayBuffer(count * skinVertexLayout.arrayStride)
  const indices = new Uint16Array(bytes)
  const values = new Float32Array(bytes)
  for (let at = 0; at < count; at++) {
    indices.set(joints.subarray(at * 4, at * 4 + 4), at * 12)
    values.set(weights.subarray(at * 4, at * 4 + 4), at * 6 + 2)
  }
  const buffer = device.createBuffer({
    size: Math.max(24, bytes.byteLength),
    usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
  })
  device.queue.writeBuffer(buffer, 0, bytes)
  return buffer
}

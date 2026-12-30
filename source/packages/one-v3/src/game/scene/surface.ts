import * as d from 'typegpu/data'

export const VertexInput = d.struct({
  world: d.vec3f,
  normal: d.vec3f,
  local: d.vec3f,
  transform: d.mat4x4f,
  uv: d.vec2f,
  custom: d.vec4f,
  instance: d.vec4f,
  time: d.f32,
})

export const VertexOutput = d.struct({
  world: d.vec3f,
  normal: d.vec3f,
  custom: d.vec4f,
})

export const SurfaceInput = d.struct({
  color: d.vec4f,
  world: d.vec3f,
  local: d.vec3f,
  normal: d.vec3f,
  geometricNormal: d.vec3f,
  view: d.vec3f,
  uv: d.vec2f,
  custom: d.vec4f,
  time: d.f32,
  roughness: d.f32,
  metalness: d.f32,
  screen: d.vec2f,
  instance: d.vec4f,
  emissive: d.vec3f,
  occlusion: d.f32,
})

/** one direct light reaching a lit surface, as a material's `light` hook sees it */
export const LightInput = d.struct({
  /** the surface's base colour after its surface hook */
  albedo: d.vec3f,
  normal: d.vec3f,
  /** toward the eye */
  view: d.vec3f,
  /** toward the light */
  direction: d.vec3f,
  /** the light's colour times its intensity here, distance and cone falloff included, before shadowing */
  color: d.vec3f,
  /** 0 fully shadowed to 1 fully lit */
  shadow: d.f32,
  roughness: d.f32,
  metalness: d.f32,
  world: d.vec3f,
})

export const Surface = d.struct({
  color: d.vec4f,
  normal: d.vec3f,
  roughness: d.f32,
  metalness: d.f32,
  emissive: d.vec3f,
  occlusion: d.f32,
})

export const attributeStride = 36

export function packVertexAttributes(geometry: {
  vertices: Float32Array
  uv?: Float32Array
  custom?: Float32Array
  uv1?: Float32Array
  alpha?: Float32Array
}): Float32Array | null {
  const count = geometry.vertices.length / 9
  if (!Number.isInteger(count)) throw new Error('invalid vertex geometry')
  const { uv, custom, uv1, alpha } = geometry
  if (!uv && !custom && !uv1 && !alpha) return null
  if (
    (uv && uv.length !== count * 2) ||
    (uv1 && uv1.length !== count * 2) ||
    (custom && custom.length !== count * 4) ||
    (alpha && alpha.length !== count)
  )
    throw new Error('invalid vertex attributes')
  const out = new Float32Array((count * attributeStride) / 4)
  for (let i = 0; i < count; i++) {
    const offset = (i * attributeStride) / 4
    if (uv) {
      out[offset] = uv[i * 2]
      out[offset + 1] = uv[i * 2 + 1]
    }
    if (custom) for (let k = 0; k < 4; k++) out[offset + 2 + k] = custom[i * 4 + k]
    if (uv1) {
      out[offset + 6] = uv1[i * 2]
      out[offset + 7] = uv1[i * 2 + 1]
    }
    if (alpha) out[offset + 8] = 1 - alpha[i]
  }
  return out
}

import * as d from 'typegpu/data'

export const EffectInput = /* @__PURE__ */ d.struct({
  color: d.vec4f,
  uv: d.vec2f,
  depth: d.f32,
  params: d.vec4f,
  time: d.f32,
  eye: d.vec3f,
  ray: d.vec3f,
})

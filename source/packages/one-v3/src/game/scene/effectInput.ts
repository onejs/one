import tgpu from 'typegpu'
import * as d from 'typegpu/data'

export const EffectInput = /* @__PURE__ */ d.struct({
  color: d.vec4f,
  uv: d.vec2f,
  /** one pixel's size in uv, for reading neighbours with sampleSceneColor and sampleSceneDepth */
  texel: d.vec2f,
  depth: d.f32,
  params: d.vec4f,
  time: d.f32,
  eye: d.vec3f,
  ray: d.vec3f,
})

// the effect pass's own bindings (`source`, `depth`, `frame`), read at any uv inside
// the camera's region; an effect lists these in $uses to sample its neighbours.
const pixelAt = /* wgsl */ `
  let low = vec2i(frame.region.xy);
  let pixel = clamp(vec2i(frame.region.xy + uv * frame.region.zw), low, low + vec2i(frame.region.zw) - 1);`

/** the scene colour at `uv`, before this effect, and before fog in the 'opaque' stage */
export const sampleSceneColor = /* @__PURE__ */ tgpu.fn(
  [d.vec2f],
  d.vec4f,
)`(uv: vec2f) -> vec4f {${pixelAt}
  return scene_sourceAt(pixel);
}`

/** the scene depth at `uv`, as `EffectInput.depth` holds it; the effect must declare `reads: { sceneDepth: true }` */
export const sampleSceneDepth = /* @__PURE__ */ tgpu.fn(
  [d.vec2f],
  d.f32,
)`(uv: vec2f) -> f32 {${pixelAt}
  return textureLoad(depth, pixel, 0);
}`

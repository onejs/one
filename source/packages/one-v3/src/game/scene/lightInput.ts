import tgpu from 'typegpu'
import * as d from 'typegpu/data'

export const LightSample = /* @__PURE__ */ d.struct({
  /** toward the light */
  direction: d.vec3f,
  /** the light's colour times its intensity here, distance and cone falloff included, before shadowing */
  color: d.vec3f,
  /** 0 fully shadowed to 1 fully lit */
  shadow: d.f32,
})

// declared by the scene lights module, which a kernel or effect that calls these pulls in

/** how many lights reach the camera being drawn */
export const lightCount = /* @__PURE__ */ tgpu.fn(
  [],
  d.u32,
)`() -> u32 { return scene_lightCount(); }`

/** what light `index` sends to a point in the world */
export const light = /* @__PURE__ */ tgpu.fn(
  [d.u32, d.vec3f],
  LightSample,
)`(index: u32, world: vec3f) -> LightSample {
  let light = scene_light(index, world);
  return LightSample(light.direction, light.color, light.shadow);
}`.$uses({ LightSample })

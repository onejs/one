import tgpu from 'typegpu'
import * as d from 'typegpu/data'
import { SurfaceInput } from './surface'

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

// what a program can see of the scene. an effect and a see-through material each declare
// `scene_pixelAt`, `scene_sourceAt`, `scene_depthAt` and `scene_distanceBehind` for these to call.

/** the scene colour at `uv`: before this effect (and before fog in the 'opaque' stage), or the solid scene behind a material that declares `reads: { sceneColor: true }` */
export const sampleSceneColor = /* @__PURE__ */ tgpu.fn(
  [d.vec2f],
  d.vec4f,
)`(uv: vec2f) -> vec4f {
  return scene_sourceAt(scene_pixelAt(uv));
}`

/** the solid scene's depth at `uv`, 1 for the sky; the effect or material must declare `reads: { sceneDepth: true }` */
export const sampleSceneDepth = /* @__PURE__ */ tgpu.fn(
  [d.vec2f],
  d.f32,
)`(uv: vec2f) -> f32 {
  return scene_depthAt(scene_pixelAt(uv));
}`

/** metres from a see-through surface to the solid scene behind it, along the view; the material must declare `reads: { sceneDepth: true }` */
export const distanceBehind = /* @__PURE__ */ tgpu.fn(
  [SurfaceInput],
  d.f32,
)`(input: SurfaceInput) -> f32 {
  return scene_distanceBehind(input.world, input.view, input.screen);
}`.$uses({ SurfaceInput })

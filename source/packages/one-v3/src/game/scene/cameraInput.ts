import tgpu from 'typegpu'
import * as d from 'typegpu/data'

export const ViewCamera = /* @__PURE__ */ d.struct({
  viewProjection: d.mat4x4f,
  inverseViewProjection: d.mat4x4f,
  eye: d.vec3f,
  /** the camera's region of its target, in pixels */
  size: d.vec2f,
})

// the compute pass's own bindings, declared by ComputeGpu; a kernel that runs inside
// a camera lists these in $uses to see what that camera has drawn.

/** the camera a kernel with `stage: 'opaque'` runs in */
export const viewCamera = /* @__PURE__ */ tgpu['~unstable'].rawCodeSnippet(
  'scene_camera.view',
  ViewCamera,
  'uniform',
  false,
)

/** the scene depth at `pixel`, 1 for the sky; the kernel must declare `reads: { sceneDepth: true }` */
export const loadSceneDepth = /* @__PURE__ */ tgpu.fn(
  [d.vec2u],
  d.f32,
)`(pixel: vec2u) -> f32 {
  return textureLoad(scene_depth, scene_pixel(pixel), 0);
}`

/** the opaque scene light at `pixel`, before fog; the kernel must declare `reads: { sceneColor: true }` */
export const loadSceneColor = /* @__PURE__ */ tgpu.fn(
  [d.vec2u],
  d.vec4f,
)`(pixel: vec2u) -> vec4f {
  return scene_opaqueLight(scene_pixel(pixel));
}`

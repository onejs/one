import { Assets } from './assets'
import * as input from './input'
import * as math from './math'

/** entities, components, schedules, plugins, hierarchy, states and time; runs anywhere including headless Bun tests */
// @ts-expect-error the namespace and the type share a name
export * as World from './worldExports'
// @ts-expect-error
export type { World } from './world'

/** unified generational asset server, budgeted LRU pools and async loaders */
export { Assets }

/** rendering, lighting, shadows, cameras, volumes, materials, picking and view presentation */
export * as Scene from './sceneExports'

/** skeletons, animation clips, players and crossfades */
export * as Animation from './animation'

/** spatial game sound, clips and mixing */
export * as Audio from './audio'

/** immediate-mode gizmos drawn for the tick they are called in */
export * as Debug from './debug'

/** keyboard, gamepads and semantic action maps, updated at the start of every tick */
export const Input = /* @__PURE__ */ input.createInput()

/** allocation-free 3D math primitives */
export const Math3D = /* @__PURE__ */ Object.freeze({
  Vec3: math.Vec3,
  Quat: math.Quat,
  Mat4: math.Mat4,
  clamp: math.clamp,
  lerp: math.lerp,
  damp: math.damp,
  smoothstep: math.smoothstep,
})

/** schemas and GPU functions, from TypeGPU */
export * as GPU from './shaders'

export { ModelViewer } from './scene/ModelViewer'
export { useResource, useWorldEvent } from './scene/react'
export type { AssetInfo, AssetMemoryStats, AssetOptions, PoolBudget } from './assets'
export type {
  ActionMap,
  ActionValues,
  ButtonState,
  GamepadAxis,
  GamepadButton,
  KeyEvent,
  Keys,
} from './input'
export type { FlyControlsOptions, FollowCameraOptions } from './scene/controls'
export type { GlbNode, GlbOptions, GlbPart } from './scene/glb'
export type { Hit, OrbitControlsOptions, PointerEventData, Ray } from './scene/input'
export type { ModelViewerPart, ModelViewerProps } from './scene/ModelViewer'
export type { FrameStats, Quality, ShadowAtlasStats } from './scene/quality'
export type { RenderTargetOptions } from './scene/renderTarget'
export type { PresentMode, ViewProps } from './scene/react'
export type {
  TextureBinding,
  TextureExternalImage,
  TextureOptions,
  TextureSlot,
  TextureSource,
  TextureWriteSource,
} from './scene/texture'
export type {
  AlphaMode,
  Geometry,
  MaterialOptions,
  MaterialUpdate,
  PickableInit,
} from './scene/components'
export type { DecalOptions } from './scene/materials'
export type {
  Bundle,
  Cursor,
  Plugin,
  Row,
  RunCondition,
  ScheduleName,
  Spawnable,
  State,
  System,
  SystemOptions,
  SystemSet,
  Vec2,
  Vec3,
  Vec4,
  WorldOptions,
  WorldSnapshot,
} from './world'

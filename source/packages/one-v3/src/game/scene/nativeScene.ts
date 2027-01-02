import * as d from 'typegpu/data'
import { assetField, Parent, renderComponent, type World } from '../world'
import {
  Accessible,
  Ambient,
  AmbientOcclusion,
  AreaLight,
  Billboard,
  Bloom,
  Camera,
  Cascades,
  ColorGrade,
  DepthOfField,
  DirectionalLight,
  EnvironmentLight,
  Exposure,
  FilmGrain,
  Fog,
  GlobalTransform,
  Hidden,
  InheritedHidden,
  InstanceBatch,
  Layers,
  Model,
  MotionBlur,
  NoShadowCast,
  NoShadowReceive,
  OrthographicCamera,
  PerspectiveCamera,
  Pickable,
  PlanarReflection,
  PointLight,
  PointerBackground,
  PointerTarget,
  Shadow,
  ShadowBounds,
  Sky,
  SpotLight,
  Tonemap,
  Transform,
  Vignette,
  Volume,
  VolumetricFog,
} from './components'
import { Effect } from './effects'
import { Atmosphere, ReflectionProbe, Skybox } from './environment'
import {
  type Hit,
  OrbitController,
  Pointer,
  registerCameraReader,
  type PointerEventData,
  type PointerPhase,
} from './input'
import { visibilityShader } from './visibility'
import { prepareBrowserWorld, startBrowserScene } from './worldBrowser'
import type { NativeWorld } from '../nativeStorage'
import type { Renderer } from './renderer'

// the frame core's schema is append-only: published bundles still drive the engine's own
// particle simulation through this word, and bundles built now never add the component
const retiredParticles = renderComponent(
  { mesh: assetField, material: assetField, maxCount: d.u32 },
  {},
  'ParticleBatch',
)

export type Targets = ReturnType<Renderer['nativeTargets']>
export type Resources = ReturnType<Renderer['nativeResources']>
export type Assets = ReturnType<Renderer['nativeAssets']>

interface WorldInput {
  (op: 3): void
  (op: 5, labels: [number, string][]): void
  (op: 7): Float64Array
  (op: 8): void
}

export interface NativeScene extends WorldInput {
  backpressured?: (resume?: () => void) => boolean
  (op: 0, width: number, height: number, targets: Targets): void
  (op: 1, settings: Float32Array, cameras: Uint32Array, acknowledged: boolean): void
  (op: 2): Float64Array
  (op: 4): void
  (op: 6, assets: Assets): void
  (op: 9): Float32Array
  (op: 10, onDemand: boolean): void
  (op: 11): void
  (op: 11, wake: () => void, report: boolean): boolean
  (op: 12, camera: number): Float32Array
  (op: 13): Uint32Array | undefined
  (op: 14): Float32Array
  (op: 16, enabled: boolean): void
  (op: 17): Float32Array
}

// a native host that reads no pointers itself, so the page forwards the canvas's pointer events
interface PagePointerScene extends NativeScene {
  (
    op: 15,
    phase: number,
    pointer: number,
    x: number,
    y: number,
    width: number,
    height: number,
    time: number,
    type: number,
    button: number,
    buttons: number,
  ): void
  readonly pagePointers: true
}

// down, move, up, cancel, and a lost capture as a cancel
const pointerEvents = [
  'pointerdown',
  'pointermove',
  'pointerup',
  'pointercancel',
  'lostpointercapture',
] as const

function forwardPointers(
  canvas: HTMLCanvasElement,
  scene: PagePointerScene,
  signal: AbortSignal,
) {
  pointerEvents.forEach((type, phase) =>
    canvas.addEventListener(
      type,
      (event) => {
        if (phase === 0) canvas.setPointerCapture(event.pointerId)
        scene(
          15,
          Math.min(phase, 3),
          event.pointerId,
          event.offsetX,
          event.offsetY,
          canvas.clientWidth,
          canvas.clientHeight,
          event.timeStamp,
          event.pointerType === 'touch' ? 1 : event.pointerType === 'pen' ? 2 : 0,
          event.button,
          event.buttons,
        )
      },
      { signal },
    ),
  )
}

declare global {
  var __peachStartWorldRenderer:
    | ((
        node: number,
        world: NativeWorld,
        shader: string,
        schema: Uint32Array,
        resources: Resources,
      ) => NativeScene | PagePointerScene)
    | undefined
}

function canvasNode(canvas: HTMLCanvasElement) {
  if (!('node' in canvas) || typeof canvas.node !== 'number' || !canvas.node)
    throw new Error('one/game needs a mounted native canvas')
  return canvas.node
}

/** ordered component IDs consumed by Frame Core on both hosts */
function nativeEngineSchema(renderer: Renderer): Uint32Array {
  return new Uint32Array([
    Transform.id,
    GlobalTransform.id,
    Parent.id,
    Model.id,
    Layers.id,
    Hidden.id,
    InheritedHidden.id,
    Billboard.id,
    NoShadowCast.id,
    NoShadowReceive.id,
    DirectionalLight.id,
    PointLight.id,
    SpotLight.id,
    Shadow.id,
    Cascades.id,
    ShadowBounds.id,
    PerspectiveCamera.id,
    OrthographicCamera.id,
    Camera.id,
    Volume.id,
    Sky.id,
    Ambient.id,
    Fog.id,
    Exposure.id,
    Bloom.id,
    Tonemap.id,
    EnvironmentLight.id,
    PlanarReflection.id,
    Pickable.id,
    PointerBackground.id,
    PointerTarget.id,
    AmbientOcclusion.id,
    ColorGrade.id,
    Vignette.id,
    FilmGrain.id,
    Effect.id,
    InstanceBatch.id,
    OrbitController.id,
    retiredParticles.id,
    Skybox.id,
    Atmosphere.id,
    ReflectionProbe.id,
    AreaLight.id,
    VolumetricFog.id,
    DepthOfField.id,
    MotionBlur.id,
    ...renderer.laterComponents.map((component) => component.id),
  ])
}

// the signal ends with the scene, and remount asks for a new one that knows more components
type MountScene = (
  renderer: Renderer,
  signal: AbortSignal,
  remount: () => void,
) => NativeScene

export async function prepareScene(
  canvas: HTMLCanvasElement,
  world: World,
  frameDue: (time: number) => boolean,
): Promise<MountScene> {
  const start = globalThis.__peachStartWorldRenderer
  const watchComponents = (
    renderer: Renderer,
    signal: AbortSignal,
    remount: () => void,
  ) => {
    for (const component of renderer.unusedComponents)
      if (world.count(component)) remount()
      else signal.addEventListener('abort', world.onAdd(component, remount))
  }
  if (start) {
    const native = world.nativeWorld
    if (!native) throw new Error('one/game needs native world storage')
    return (renderer, signal, remount) => {
      const scene = start(
        canvasNode(canvas),
        native,
        visibilityShader,
        nativeEngineSchema(renderer),
        renderer.nativeResources(),
      )
      watchComponents(renderer, signal, remount)
      if ('pagePointers' in scene) forwardPointers(canvas, scene, signal)
      return scene
    }
  }
  const host = await prepareBrowserWorld()
  world.attachNativeWorld(host.create)
  return (renderer, signal, remount) => {
    const context = canvas.getContext('webgpu')
    if (!context) throw new Error('one/game needs a WebGPU canvas')
    watchComponents(renderer, signal, remount)
    return startBrowserScene(
      host,
      canvas,
      context,
      world,
      visibilityShader,
      nativeEngineSchema(renderer),
      renderer.nativeResources(),
      frameDue,
    )
  }
}

export function bindSceneCameraReader(world: World, scene: NativeScene) {
  return registerCameraReader(world, (camera) => {
    const v = scene(12, camera)
    if (v.length !== 40) return
    return {
      viewProj: v.subarray(0, 16),
      eye: [v[16], v[17], v[18]],
      forward: [v[19], v[20], v[21]],
      right: [v[22], v[23], v[24]],
      up: [v[25], v[26], v[27]],
      fov: v[28],
      aspect: v[29],
      viewOffset: [v[30], v[31]],
      orthoHeight: v[32],
      near: v[33],
      far: v[34],
      viewport: [v[35], v[36], v[37], v[38]],
    }
  })
}

const nativePhases: readonly PointerPhase[] = ['down', 'move', 'up', 'cancel']

/** drains native C++ Interaction pointer samples into the World's Scene.Pointer message queue */
export function readNativePointers(world: World, native: WorldInput): boolean {
  const values = native(7)
  if (!values.length) return false
  if (values.length % 23) throw new Error('invalid native pointer samples')
  for (let i = 0; i < values.length; i += 23) {
    const phase = nativePhases[values[i]]
    if (!phase) throw new Error('invalid native pointer phase')
    const hit: Hit | null =
      values[i + 15] < 0
        ? null
        : {
            entity: values[i + 15],
            point: [values[i + 16], values[i + 17], values[i + 18]],
            normal: [values[i + 19], values[i + 20], values[i + 21]],
            distance: values[i + 22],
          }
    const sample: PointerEventData = {
      phase,
      pointerId: values[i + 1],
      pointerType: values[i + 2] === 1 ? 'touch' : values[i + 2] === 2 ? 'pen' : 'mouse',
      button: values[i + 3],
      buttons: values[i + 4],
      timeStamp: values[i + 5],
      viewport: [values[i + 6], values[i + 7]],
      ray: {
        origin: [values[i + 8], values[i + 9], values[i + 10]],
        direction: [values[i + 11], values[i + 12], values[i + 13]],
      },
      target: values[i + 14] < 0 ? null : values[i + 14],
      hit,
    }
    world.write(Pointer, sample)
  }
  world.requestRender()
  return true
}

export function updateSceneLabels(
  world: World,
  native: WorldInput,
  previous: Map<number, string>,
): Map<number, string> {
  let count = 0
  let changed = false
  for (const row of world.query(Accessible, Pickable)) {
    count++
    if (previous.get(row.id) !== row.get(Accessible).label) {
      changed = true
      break
    }
  }
  if (!changed && count === previous.size) return previous
  const next = collectAccessibleLabels(world)
  native(5, Array.from(next))
  return next
}

export function writeNativeSceneSettings(
  out: Float32Array,
  world: World,
  shadowScale: number,
  logicalWidth: number,
  logicalHeight: number,
) {
  out[0] = world.dt
  out[1] = world.paused ? 0 : world.speed
  out[2] = world.time
  out[3] = shadowScale
  out[4] = Math.max(1, logicalWidth)
  out[5] = Math.max(1, logicalHeight)
}

function collectAccessibleLabels(world: World): Map<number, string> {
  const next = new Map<number, string>()
  for (const row of world.query(Accessible, Pickable))
    next.set(row.id, row.get(Accessible).label)
  return next
}

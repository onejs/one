import * as d from 'typegpu/data'
import { attachWorldAssets } from '../assets'
import { clamp, lookAt, normalize3, type Vec2Tuple, type Vec3Tuple } from '../math'
import {
  message,
  plugin,
  renderComponent,
  Schedule,
  system,
  type Message,
  type Plugin,
  type World,
} from '../world'
import { Transform } from './components'
import { propagateHierarchy } from './hierarchy'

export type Ray = {
  readonly origin: [number, number, number]
  readonly direction: [number, number, number]
}

export type Hit = {
  readonly entity: number
  readonly point: [number, number, number]
  readonly normal: [number, number, number]
  readonly distance: number
}

export type PointerPhase = 'down' | 'move' | 'up' | 'cancel'

export type PointerEventData = {
  readonly phase: PointerPhase
  readonly pointerId: number
  readonly pointerType: 'mouse' | 'touch' | 'pen'
  readonly button: number
  readonly buttons: number
  readonly timeStamp: number
  readonly viewport: [number, number]
  readonly ray: Ray
  readonly target: number | null
  readonly hit: Hit | null
}

/** ordered per-tick pointer event stream carrying down/move/up/cancel */
export const Pointer: Message<PointerEventData> = message<PointerEventData>()

type CameraProjectionSnapshot = {
  readonly viewProj: Float32Array
  readonly eye: [number, number, number]
  readonly right: [number, number, number]
  readonly up: [number, number, number]
  readonly forward: [number, number, number]
  readonly fov: number
  readonly orthoHeight: number
  readonly near: number
  readonly far: number
  readonly aspect: number
  readonly viewOffset: [number, number]
  readonly viewport: [number, number, number, number] // pixel rect [x, y, w, h] in logical CSS pixels
}

type CameraReader = (camera: number) => CameraProjectionSnapshot | undefined
const cameraReaders = new WeakMap<World, Set<CameraReader>>()

export function registerCameraReader(world: World, read: CameraReader) {
  let readers = cameraReaders.get(world)
  if (!readers) cameraReaders.set(world, (readers = new Set()))
  readers.add(read)
  return () => readers.delete(read)
}

/** @internal reads the last presented snapshot for a camera */
function getCameraSnapshot(
  world: World,
  camera: number,
): CameraProjectionSnapshot | undefined {
  for (const read of cameraReaders.get(world) ?? []) {
    const snapshot = read(camera)
    if (snapshot) return snapshot
  }
}

/** world-space ray from logical viewport coordinates [x, y] relative to the view's top left */
export function ray(world: World, camera: number, viewport: Vec2Tuple): Ray | null {
  const snap = getCameraSnapshot(world, camera)
  if (!snap) return null
  const [vx, vy, vw, vh] = snap.viewport
  const ndcX = ((viewport[0] - vx) / vw) * 2 - 1
  const ndcY = -(((viewport[1] - vy) / vh) * 2 - 1)
  if (snap.fov > 0) {
    const tanHalf = Math.tan(snap.fov * 0.5)
    const sx = (ndcX - snap.viewOffset[0] * 2) * tanHalf * snap.aspect
    const sy = (ndcY + snap.viewOffset[1] * 2) * tanHalf
    const dir = normalize3([
      snap.forward[0] + snap.right[0] * sx + snap.up[0] * sy,
      snap.forward[1] + snap.right[1] * sx + snap.up[1] * sy,
      snap.forward[2] + snap.right[2] * sx + snap.up[2] * sy,
    ])
    return { origin: [snap.eye[0], snap.eye[1], snap.eye[2]], direction: dir }
  }
  const halfH = snap.orthoHeight * 0.5
  const halfW = halfH * snap.aspect
  const ox = snap.eye[0] + snap.right[0] * ndcX * halfW + snap.up[0] * ndcY * halfH
  const oy = snap.eye[1] + snap.right[1] * ndcX * halfW + snap.up[1] * ndcY * halfH
  const oz = snap.eye[2] + snap.right[2] * ndcX * halfW + snap.up[2] * ndcY * halfH
  return {
    origin: [ox, oy, oz],
    direction: [snap.forward[0], snap.forward[1], snap.forward[2]],
  }
}

/** projects a world-space point into logical viewport pixels; null if behind or outside near/far */
export function project(
  world: World,
  camera: number,
  point: Vec3Tuple,
): [number, number] | null {
  const snap = getCameraSnapshot(world, camera)
  if (!snap) return null
  const m = snap.viewProj
  const x = point[0],
    y = point[1],
    z = point[2]
  const cx = m[0] * x + m[4] * y + m[8] * z + m[12]
  const cy = m[1] * x + m[5] * y + m[9] * z + m[13]
  const cz = m[2] * x + m[6] * y + m[10] * z + m[14]
  const cw = m[3] * x + m[7] * y + m[11] * z + m[15]
  if (cw <= 0) return null
  const ndcZ = cz / cw
  if (ndcZ < 0 || ndcZ > 1) return null
  const ndcX = cx / cw
  const ndcY = cy / cw
  const [vx, vy, vw, vh] = snap.viewport
  return [vx + (ndcX * 0.5 + 0.5) * vw, vy + (0.5 - ndcY * 0.5) * vh]
}

// opt-in orbitControls plugin (handles only unclaimed pointers, smooth coasting)

/** @internal ECS component read by Peach native C++ OrbitMotion for zero-latency 120Hz touch orbit */
export const OrbitController = renderComponent(
  {
    target: d.vec3f,
    polarRange: d.vec2f,
    radiusRange: d.vec2f,
    rotateSpeed: d.f32,
    zoomSpeed: d.f32,
  },
  { polarRange: [0.2, 1.4], radiusRange: [4, 60], rotateSpeed: 1, zoomSpeed: 1 },
  'OrbitController',
)

export type OrbitControlsOptions = {
  target?: Vec3Tuple
  azimuth?: number
  polar?: number
  radius?: number
  polarRange?: [number, number]
  radiusRange?: [number, number]
  rotateSpeed?: number
  zoomSpeed?: number
  /** radians per second the camera circles its target while nobody is dragging */
  autoRotate?: number
}

export function orbitControls(
  camera: number,
  options: OrbitControlsOptions = {},
): Plugin {
  return plugin(`scene:orbitControls:${camera}`, (world) => {
    const target: [number, number, number] = options.target
      ? [options.target[0], options.target[1], options.target[2]]
      : [0, 0, 0]
    const polarRange: [number, number] = options.polarRange ?? [0.15, 1.48]
    const radiusRange: [number, number] = options.radiusRange ?? [2, 120]
    const rotateSpeed = options.rotateSpeed ?? 1
    const zoomSpeed = options.zoomSpeed ?? 1
    const autoRotate = options.autoRotate ?? 0

    // initialize spherical state from options or current camera transform
    let azimuth = options.azimuth ?? 0.6
    let polar = options.polar ?? 0.9
    let radius = options.radius ?? 18
    if (
      options.azimuth === undefined &&
      options.polar === undefined &&
      options.radius === undefined &&
      world.alive(camera) &&
      world.has(camera, Transform)
    ) {
      const p = world.entity(camera).get(Transform).position
      const dx = p.x - target[0]
      const dy = p.y - target[1]
      const dz = p.z - target[2]
      const dist = Math.hypot(dx, dy, dz)
      if (dist > 1e-4) {
        radius = clamp(dist, radiusRange[0], radiusRange[1])
        polar = clamp(Math.acos(clamp(dy / dist, -1, 1)), polarRange[0], polarRange[1])
        azimuth = Math.atan2(dx, dz)
      }
    }

    if (world.alive(camera) && !world.has(camera, OrbitController)) {
      world.add(
        camera,
        OrbitController({
          target,
          polarRange,
          radiusRange,
          rotateSpeed,
          zoomSpeed,
        }),
      )
    }

    const pointers = new Map<
      number,
      { x: number; y: number; startX: number; startY: number; moved: boolean }
    >()
    let span = 0
    let spinAzimuth = 0
    let spinPolar = 0
    const slop = 10
    const coast = 0.3

    const applyPose = () => {
      if (!world.alive(camera) || !world.has(camera, Transform)) return
      const sinP = Math.sin(polar)
      const eye: [number, number, number] = [
        target[0] + sinP * Math.sin(azimuth) * radius,
        target[1] + Math.cos(polar) * radius,
        target[2] + sinP * Math.cos(azimuth) * radius,
      ]
      const pose = lookAt(eye, target)
      const t = world.entity(camera).get(Transform)
      t.position.set(pose.position[0], pose.position[1], pose.position[2])
      t.rotation.set(
        pose.rotation[0],
        pose.rotation[1],
        pose.rotation[2],
        pose.rotation[3],
      )
    }

    applyPose()

    const orbitSystem = system(
      (w, dt) => {
        let moved = false
        for (const e of w.read(Pointer)) {
          // orbit only processes unclaimed pointers
          if (e.target !== null) continue
          const [x, y] = e.viewport
          if (e.phase === 'down') {
            spinAzimuth = 0
            spinPolar = 0
            span = 0
            pointers.set(e.pointerId, { x, y, startX: x, startY: y, moved: false })
            if (pointers.size > 1) {
              for (const p of pointers.values()) p.moved = true
            }
          } else if (e.phase === 'move') {
            const p = pointers.get(e.pointerId)
            if (!p) continue
            if (!p.moved) {
              if (Math.hypot(x - p.startX, y - p.startY) < slop) continue
              p.moved = true
              p.x = x
              p.y = y
              continue
            }
            const dx = x - p.x
            const dy = y - p.y
            p.x = x
            p.y = y
            if (pointers.size === 1) {
              const dAz = -dx * 0.008 * rotateSpeed
              const dPol = -dy * 0.005 * rotateSpeed
              azimuth += dAz
              polar = clamp(polar + dPol, polarRange[0], polarRange[1])
              const stepDt = Math.max(dt, 1 / 120)
              spinAzimuth = dAz / stepDt
              spinPolar = dPol / stepDt
              moved = true
            } else {
              let first: { x: number; y: number } | undefined
              let nextSpan = 0
              for (const other of pointers.values()) {
                if (!first) first = other
                else {
                  nextSpan = Math.hypot(first.x - other.x, first.y - other.y)
                  break
                }
              }
              if (span > 0 && nextSpan > 0) {
                const factor = 1 + (span / nextSpan - 1) * zoomSpeed
                radius = clamp(radius * factor, radiusRange[0], radiusRange[1])
                moved = true
              }
              span = nextSpan
            }
          } else if (e.phase === 'up' || e.phase === 'cancel') {
            pointers.delete(e.pointerId)
            span = 0
            if (e.phase === 'cancel') {
              spinAzimuth = 0
              spinPolar = 0
            }
          }
        }

        if (pointers.size === 0 && (spinAzimuth !== 0 || spinPolar !== 0)) {
          const decay = Math.exp(-dt / coast)
          const travel = coast * (1 - decay)
          azimuth += spinAzimuth * travel
          const nextPolar = clamp(
            polar + spinPolar * travel,
            polarRange[0],
            polarRange[1],
          )
          spinAzimuth *= decay
          spinPolar = nextPolar === polar + spinPolar * travel ? spinPolar * decay : 0
          polar = nextPolar
          if (Math.abs(spinAzimuth) < 0.02) spinAzimuth = 0
          if (Math.abs(spinPolar) < 0.02) spinPolar = 0
          moved = true
        }

        if (autoRotate && pointers.size === 0) {
          azimuth += autoRotate * dt
          moved = true
        }

        if (moved) applyPose()
      },
      { schedule: Schedule.Update },
    )

    world.systems(orbitSystem)
  })
}

/** @internal filled by modules on first use, so worlds carry only the code their app reaches */
export const sceneHooks: {
  first: Set<(world: World) => void>
  late: Set<(world: World) => void>
  animated?: WeakSet<World>
  afterHierarchy?: (world: World) => void
  unmount?: (world: World) => void
  browser?: (world: World, wake: () => void, signal: AbortSignal) => () => boolean
  native?: (world: World, signal: AbortSignal) => (drain: () => Float32Array) => void
} = { first: new Set(), late: new Set() }

const runHooks = system(
  (world) => {
    for (const run of sceneHooks.first) run(world)
  },
  { schedule: Schedule.First },
)

const runLateHooks = system(
  (world, dt) => {
    for (const run of sceneHooks.late) run(world)
    propagateHierarchy(world, dt)
    sceneHooks.afterHierarchy?.(world)
  },
  { schedule: Schedule.PostUpdate },
)

/** bundles the core scene plugins: hierarchy propagation, input and asset lifetime attachment */
export function defaults(): Plugin {
  return plugin('scene:defaults', (world) => {
    attachWorldAssets(world)
    world.systems(runHooks, runLateHooks)
  })
}

import { installInput, keys } from '../input'
import { clamp, damp, lookAt, Quat, turn, type Vec3Tuple } from '../math'
import { plugin, Schedule, system, type Plugin } from '../world'
import { Transform } from './components'
import { globalTransform } from './hierarchy'
import { Pointer } from './input'

// local +z is forward and yaw 0 faces +z
const yawOf = (q: readonly [number, number, number, number]) => {
  const [fx, , fz] = Quat.rotate(q, [0, 0, 1])
  return Math.atan2(fx, fz)
}

export type FollowCameraOptions = {
  /** camera position in the target's yaw frame, where -z is behind; default [0, 2.5, -6] */
  offset?: Vec3Tuple
  /** how quickly the camera catches up, per second; default 6 */
  stiffness?: number
  /** roll in radians per radian-per-second the target turns, default 0 */
  bank?: number
}

/** keeps `camera` behind `target` as it moves and turns, looking at it */
export function followCamera(
  camera: number,
  target: number,
  { offset = [0, 2.5, -6], stiffness = 6, bank = 0 }: FollowCameraOptions = {},
): Plugin {
  return plugin(`scene:followCamera:${camera}`, (world) => {
    let eye: [number, number, number] | undefined
    let lastYaw = 0
    let roll = 0
    world.systems(
      system(
        (w, dt) => {
          if (!w.alive(camera) || !w.alive(target) || !w.has(camera, Transform)) return
          const pose = globalTransform(w, target)
          const yaw = yawOf(pose.rotation)
          const back = Quat.rotate(turn(yaw), offset)
          const goal: Vec3Tuple = [
            pose.position[0] + back[0],
            pose.position[1] + back[1],
            pose.position[2] + back[2],
          ]
          if (!eye || dt <= 0) {
            eye = [goal[0], goal[1], goal[2]]
            lastYaw = yaw
          } else {
            for (let i = 0; i < 3; i++) eye[i] = damp(eye[i], goal[i], stiffness, dt)
            const rate = Math.atan2(Math.sin(yaw - lastYaw), Math.cos(yaw - lastYaw)) / dt
            lastYaw = yaw
            roll = damp(roll, clamp(-rate * bank, -0.6, 0.6), stiffness, dt)
          }
          const view = lookAt(eye, pose.position)
          const t = w.entity(camera).get(Transform)
          const rotation = roll
            ? Quat.multiply(view.rotation, turn(0, 0, roll))
            : view.rotation
          t.position.set(eye[0], eye[1], eye[2])
          t.rotation.set(rotation[0], rotation[1], rotation[2], rotation[3])
        },
        { schedule: Schedule.Update },
      ),
    )
  })
}

export type FlyControlsOptions = {
  /** meters per second, default 5 */
  speed?: number
  /** look sensitivity multiplier, default 1 */
  lookSpeed?: number
}

/** WASD moves, E and Q rise and sink, Shift runs, and dragging unclaimed pointers looks around */
export function flyControls(
  camera: number,
  { speed = 5, lookSpeed = 1 }: FlyControlsOptions = {},
): Plugin {
  return plugin(`scene:flyControls:${camera}`, (world) => {
    installInput()
    let yaw = 0
    let pitch = 0
    if (world.alive(camera) && world.has(camera, Transform)) {
      const r = world.entity(camera).get(Transform).rotation
      const forward = Quat.rotate([r.x, r.y, r.z, r.w], [0, 0, 1])
      yaw = Math.atan2(forward[0], forward[2])
      pitch = -Math.asin(clamp(forward[1], -1, 1))
    }
    const drags = new Map<number, [number, number]>()
    let turned = true
    world.systems(
      system(
        (w, dt) => {
          if (!w.alive(camera) || !w.has(camera, Transform)) return
          for (const e of w.read(Pointer)) {
            if (e.target !== null) continue
            const last = drags.get(e.pointerId)
            if (e.phase === 'down') drags.set(e.pointerId, e.viewport)
            else if (e.phase !== 'move') drags.delete(e.pointerId)
            else if (last) {
              yaw -= (e.viewport[0] - last[0]) * 0.005 * lookSpeed
              pitch = clamp(
                pitch + (e.viewport[1] - last[1]) * 0.005 * lookSpeed,
                -1.5,
                1.5,
              )
              drags.set(e.pointerId, e.viewport)
              turned = true
            }
          }
          const k = w.get(keys)
          const axis = (pos: string, neg: string) =>
            (k.pressed(pos) ? 1 : 0) - (k.pressed(neg) ? 1 : 0)
          const ahead = axis('KeyW', 'KeyS')
          const side = axis('KeyD', 'KeyA')
          const rise = axis('KeyE', 'KeyQ')
          const rotation = turn(yaw, pitch)
          const t = w.entity(camera).get(Transform)
          if (ahead || side || rise) {
            const step =
              speed * dt * (k.pressed('ShiftLeft') || k.pressed('ShiftRight') ? 3 : 1)
            const forward = Quat.rotate(rotation, [0, 0, 1])
            const right = Quat.rotate(rotation, [-1, 0, 0])
            const p = t.position
            p.set(
              p.x + (forward[0] * ahead + right[0] * side) * step,
              p.y + (forward[1] * ahead + right[1] * side + rise) * step,
              p.z + (forward[2] * ahead + right[2] * side) * step,
            )
          }
          if (turned) t.rotation.set(rotation[0], rotation[1], rotation[2], rotation[3])
          turned = false
        },
        { schedule: Schedule.Update },
      ),
    )
  })
}

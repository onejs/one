// immediate-mode gizmos: calls made during a tick draw that tick as instanced thin unlit boxes
import { aim, Quat, type Vec3Tuple } from './math'
import { Model, NoShadowCast, Transform, material, mesh } from './scene/components'
import { box as boxGeometry } from './scene/geometry'
import { globalTransform } from './scene/hierarchy'
import { sceneHooks, type Ray } from './scene/input'
import type { World } from './world'

type Color = readonly [number, number, number, number]
type Rotation = readonly [number, number, number, number]

const yellow: Color = [1, 0.85, 0.1, 1]
const thickness = 0.015
const queued = new WeakMap<World, number[]>()
const pools = new WeakMap<World, { ids: number[]; shown: number }>()
let shape: { mesh: number; material: number } | undefined

function flush(world: World) {
  const lines = queued.get(world) ?? []
  let pool = pools.get(world)
  if (!pool) pools.set(world, (pool = { ids: [], shown: 0 }))
  const count = lines.length / 10
  if (!count && !pool.shown) return
  shape ??= {
    mesh: mesh(boxGeometry({ size: [1, 1, 1] })),
    material: material({ shading: 'unlit', tonemapped: false }),
  }
  while (pool.ids.length < count)
    pool.ids.push(world.spawn(Transform(), Model({ ...shape }), NoShadowCast()))
  for (let i = 0; i < Math.max(count, pool.shown); i++) {
    const entity = world.entity(pool.ids[i])
    const t = entity.get(Transform)
    if (i >= count) {
      t.scale.set(0, 0, 0)
      continue
    }
    const at = i * 10
    const from: Vec3Tuple = [lines[at], lines[at + 1], lines[at + 2]]
    const delta: Vec3Tuple = [
      lines[at + 3] - from[0],
      lines[at + 4] - from[1],
      lines[at + 5] - from[2],
    ]
    const length = Math.hypot(delta[0], delta[1], delta[2])
    const rotation = aim(length > 1e-6 ? delta : [0, 0, 1])
    t.position.set(from[0] + delta[0] / 2, from[1] + delta[1] / 2, from[2] + delta[2] / 2)
    t.rotation.set(rotation[0], rotation[1], rotation[2], rotation[3])
    t.scale.set(thickness, thickness, Math.max(length, thickness))
    entity
      .get(Model)
      .color.set(lines[at + 6], lines[at + 7], lines[at + 8], lines[at + 9])
  }
  pool.shown = count
  lines.length = 0
}

/** a segment from `from` to `to`, drawn for the current tick */
export function line(
  world: World,
  from: Vec3Tuple,
  to: Vec3Tuple,
  color: Color = yellow,
) {
  sceneHooks.late.add(flush)
  let lines = queued.get(world)
  if (!lines) queued.set(world, (lines = []))
  lines.push(
    from[0],
    from[1],
    from[2],
    to[0],
    to[1],
    to[2],
    color[0],
    color[1],
    color[2],
    color[3],
  )
}

export function ray(world: World, r: Ray, length = 10, color: Color = yellow) {
  const [x, y, z] = r.origin
  const [dx, dy, dz] = r.direction
  line(world, [x, y, z], [x + dx * length, y + dy * length, z + dz * length], color)
}

export function box(
  world: World,
  center: Vec3Tuple,
  size: Vec3Tuple,
  rotation: Rotation = [0, 0, 0, 1],
  color: Color = yellow,
) {
  const corner = (i: number) => {
    const local = Quat.rotate(rotation, [
      (i & 1 ? 0.5 : -0.5) * size[0],
      (i & 2 ? 0.5 : -0.5) * size[1],
      (i & 4 ? 0.5 : -0.5) * size[2],
    ])
    const at: Vec3Tuple = [
      center[0] + local[0],
      center[1] + local[1],
      center[2] + local[2],
    ]
    return at
  }
  for (let i = 0; i < 8; i++)
    for (const bit of [1, 2, 4])
      if (!(i & bit)) line(world, corner(i), corner(i | bit), color)
}

export function sphere(
  world: World,
  center: Vec3Tuple,
  radius: number,
  color: Color = yellow,
) {
  const segments = 24
  const point = (axis: number, angle: number): Vec3Tuple => {
    const a = Math.cos(angle) * radius
    const b = Math.sin(angle) * radius
    return axis === 0
      ? [center[0], center[1] + a, center[2] + b]
      : axis === 1
        ? [center[0] + a, center[1], center[2] + b]
        : [center[0] + a, center[1] + b, center[2]]
  }
  for (let axis = 0; axis < 3; axis++)
    for (let i = 0; i < segments; i++)
      line(
        world,
        point(axis, (i / segments) * Math.PI * 2),
        point(axis, ((i + 1) / segments) * Math.PI * 2),
        color,
      )
}

/** the x (red), y (green) and z (blue) axes of an entity's world transform */
export function axes(world: World, entity: number, size = 1) {
  const pose = globalTransform(world, entity)
  const [x, y, z] = pose.position
  const colors: Color[] = [
    [1, 0.2, 0.2, 1],
    [0.2, 1, 0.2, 1],
    [0.2, 0.4, 1, 1],
  ]
  for (let i = 0; i < 3; i++) {
    const unit: Vec3Tuple = [i === 0 ? size : 0, i === 1 ? size : 0, i === 2 ? size : 0]
    const d = Quat.rotate(pose.rotation, unit)
    line(world, [x, y, z], [x + d[0], y + d[1], z + d[2]], colors[i])
  }
}

/** a square grid on the ground plane, centered on the origin */
export function grid(
  world: World,
  {
    size,
    step,
    color = [0.5, 0.5, 0.5, 1],
  }: { size: number; step: number; color?: Color },
) {
  const half = size / 2
  for (let at = -half; at <= half + 1e-6; at += step) {
    line(world, [at, 0, -half], [at, 0, half], color)
    line(world, [-half, 0, at], [half, 0, at], color)
  }
}

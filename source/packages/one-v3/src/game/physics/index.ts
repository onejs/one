import * as d from 'typegpu/data'
import { Transform } from '../scene/components'
import {
  component,
  enumField,
  message,
  Parent,
  plugin,
  set,
  system,
  type Message,
  type World,
} from '../world'
import { createPhysics } from './backend'
import type { Hit } from '../scene/input'
import type { PhysicsDriver } from './physicsContract'

type Vec3 = readonly [number, number, number]
const RigidBody = component(
  { type: enumField('dynamic', 'static', 'kinematic'), mass: d.f32 },
  { mass: 1 },
  'RigidBody',
)
const Collider = component(
  {
    shape: enumField('box', 'sphere', 'capsule', 'plane'),
    size: d.vec3f,
    radius: d.f32,
    height: d.f32,
    friction: d.f32,
    restitution: d.f32,
  },
  { size: [1, 1, 1], radius: 0.5, height: 1, friction: 0.5 },
  'Collider',
)
const Velocity = component({ linear: d.vec3f, angular: d.vec3f }, {}, 'Velocity')
const phases = ['begin', 'persist', 'end'] as const

type Collision = {
  readonly a: number
  readonly b: number
  readonly phase: (typeof phases)[number]
  readonly point: Vec3
  readonly normal: Vec3
  readonly impulse: number
}

type Simulation = {
  driver?: PhysicsDriver
  error?: Error
  epoch: number
  revision: number
  readRevision: number
  events: Collision[]
}
const simulations = new WeakMap<World, Simulation>()
const components = new Uint32Array([
  Transform.id,
  RigidBody.id,
  Collider.id,
  Velocity.id,
  Parent.id,
])
const physicsSet = set('physics')
const entityLimit = 1 << 20

const Collision: Message<Collision> = {
  ...message<Collision>(),
  readNative(world: World, written: readonly Collision[]): readonly Collision[] {
    const simulation = simulations.get(world)
    if (!simulation?.driver || simulation.epoch !== world.changeEpoch) return written
    const { events } = simulation
    if (simulation.readRevision !== simulation.revision) {
      const records = simulation.driver(2)
      const ints = new Uint32Array(records)
      const floats = new Float32Array(records)
      for (let at = events.length * 10; at < ints.length; at += 10) {
        events.push({
          a: ints[at],
          b: ints[at + 1],
          phase: phases[ints[at + 2]],
          point: [floats[at + 3], floats[at + 4], floats[at + 5]],
          normal: [floats[at + 6], floats[at + 7], floats[at + 8]],
          impulse: floats[at + 9],
        })
      }
      simulation.readRevision = simulation.revision
    }
    return written.length ? [...written, ...events] : events
  },
}

function physicsPlugin({ gravity = [0, -9.81, 0] }: { gravity?: Vec3 } = {}) {
  const acceleration = new Float32Array(gravity)
  if (acceleration.length !== 3 || !acceleration.every(Number.isFinite))
    throw new RangeError('physics gravity must be a finite vector')
  return plugin('physics', (world) => {
    const simulation: Simulation = {
      epoch: 0,
      revision: 0,
      readRevision: 0,
      events: [],
    }
    simulations.set(world, simulation)
    const create = createPhysics(acceleration, components)
    if (create instanceof Promise) {
      void create.then(
        (driver) => {
          simulation.driver = driver
          world.requestRender()
        },
        (error: unknown) => {
          simulation.error = new Error('one/game/physics could not load Jolt', {
            cause: error,
          })
          world.requestRender()
        },
      )
    } else simulation.driver = create

    const transform = world.dataStore(Transform.id)
    const rigidBody = world.dataStore(RigidBody.id).columns
    const collider = world.dataStore(Collider.id).columns
    const velocity = world.dataStore(Velocity.id)
    world.systems(
      system(
        (w, dt) => {
          if (simulation.error) throw simulation.error
          if (!simulation.driver) return
          const { ids, mask } = w.entityColumns()
          const epoch = w.changeEpoch
          const range = simulation.driver(
            0,
            w.extent,
            dt,
            epoch,
            ids,
            mask,
            rigidBody.type,
            rigidBody.mass,
            collider.shape,
            collider.size,
            collider.radius,
            collider.height,
            collider.friction,
            collider.restitution,
            transform.columns.position,
            transform.columns.rotation,
            velocity.columns.linear,
            velocity.columns.angular,
            transform.changedTick,
            velocity.changedTick,
          )
          if (range === -1) throw new Error('one/game/physics could not step Jolt')
          if (range < 0)
            throw new RangeError(
              `one/game/physics invalid body or collider on entity ${-range}`,
            )
          if (simulation.epoch !== epoch) {
            simulation.epoch = epoch
            simulation.events = []
          }
          simulation.revision++
          if (range) {
            const first = range % entityLimit
            const last = Math.floor(range / entityLimit) - 1
            transform.changeSeq++
            transform.dirtyOverflow = true
            velocity.changeSeq++
            velocity.dirtyOverflow = true
            transform.shared?.position.mark(first)
            transform.shared?.position.mark(last)
            transform.shared?.rotation.mark(first)
            transform.shared?.rotation.mark(last)
            w.requestRender()
          }
        },
        { inSet: physicsSet },
      ),
    )
  })
}

function raycast(
  world: World,
  ray: { origin: Vec3; direction: Vec3 },
  { maxDistance }: { maxDistance: number },
): Hit | null {
  const simulation = simulations.get(world)
  if (simulation?.error) throw simulation.error
  if (!simulation?.driver || !simulation.revision) return null
  const [x, y, z] = ray.direction
  const length = Math.hypot(x, y, z)
  const input = new Float32Array([
    ...ray.origin,
    x / length,
    y / length,
    z / length,
    maxDistance,
  ])
  if (input.length !== 7 || input[6] <= 0 || !input.every(Number.isFinite))
    throw new RangeError('physics ray must be finite and have positive length')
  const record = simulation.driver(1, input)
  if (!record) return null
  const values = new Float32Array(record)
  return {
    entity: new Uint32Array(record)[0],
    point: [values[1], values[2], values[3]],
    normal: [values[4], values[5], values[6]],
    distance: values[7],
  }
}

export const Physics = Object.freeze({
  plugin: physicsPlugin,
  RigidBody,
  Collider,
  Velocity,
  raycast,
  Collision,
})

import { GPU, Scene, World, type Vec3 } from 'one/game'
import {
  Cleared,
  Ended,
  Enemy,
  Over,
  Running,
  Tide,
  Wave,
  WaveStarted,
} from './components'
import { tileAt, top, waterLevel, type Island } from './island'

export const DropBoulder = World.command({})
export const BoulderReady = World.resource(GPU.u32, 0)

const { Model, Transform, color } = Scene
const { sphere, torus, merge } = Scene.geometry
const radius = 1.12
const launchDistance = 1.75
const damage = 260

const boulderMesh = Scene.mesh(stoneGeometry())
const chipMesh = Scene.mesh(sphere({ radius: 1, segments: 5, rings: 4, flat: true }))
const splashMesh = Scene.mesh(
  merge(
    torus({ radius: 1, tube: 0.035, segments: 36, sides: 4 }),
    torus({ radius: 0.76, tube: 0.024, segments: 30, sides: 4 }),
  ),
)
const debrisMaterial = Scene.material({ alpha: 'blend' })
const splashMaterial = Scene.material({ shading: 'unlit', alpha: 'add' })
const dustTint = color('#dec3a1')
const sprayTint = color('#b6e9fc')
const foamTint = color('#96ecf7', 0.85)

function stoneGeometry() {
  const shape = sphere({ radius, segments: 14, rings: 9, flat: true })
  const { vertices } = shape
  const stone = color('#797770')
  const quartz = color('#c3b69e')
  const moss = color('#777d4c')
  for (let i = 0; i < vertices.length; i += 9) {
    const [x, y, z] = [vertices[i], vertices[i + 1], vertices[i + 2]]
    const [nx, ny, nz] = [vertices[i + 3], vertices[i + 4], vertices[i + 5]]
    const relief = 0.99 + Math.sin(6 * x + y) * Math.cos(5 * z - y) * 0.045
    const grain = 0.83 + 0.17 * Math.sin(nx * 19 + ny * 13 - nz * 23)
    const seam = Math.abs(ny + nx * 0.36 - nz * 0.28 + Math.sin(nz * 5) * 0.1)
    const tint = seam < 0.13 ? quartz : ny > 0.25 && nz < -0.2 ? moss : stone
    vertices[i] = x * relief
    vertices[i + 1] = y * relief
    vertices[i + 2] = z * relief
    vertices[i + 6] = tint[0] * grain
    vertices[i + 7] = tint[1] * grain
    vertices[i + 8] = tint[2] * grain
  }
  shape.radius *= 1.035
  return shape
}

type Rock = {
  dx: number
  dz: number
  distance: number
  speed: number
  fall: number
  angle: number
  dustAt: number
  landed: boolean
  sinking: boolean
  wave: number
  struck: Set<number>
}

const Boulder = World.js<Rock>('Boulder')
const BoulderChip = World.component(
  { velocity: GPU.vec3f, age: GPU.f32, life: GPU.f32, size: GPU.f32, wet: GPU.u32 },
  undefined,
  'BoulderChip',
)
const BoulderFoam = World.component({ age: GPU.f32 }, undefined, 'BoulderFoam')

type GameWorld = ReturnType<typeof World.create>

export function installBoulder(
  world: GameWorld,
  island: Island,
  hit: (id: number, damage: number, quiet: boolean) => void,
) {
  const home = island.tiles[island.center]
  const previous = world.interpolate(Transform)

  function groundAt(dx: number, dz: number, distance: number) {
    const index = tileAt(island, home.x + dx * distance, home.z + dz * distance)
    if (index === undefined) return
    const tile = island.tiles[index]
    return top(tile.height) + (tile.rock ? 0.16 : 0)
  }

  function aim() {
    const foes = world.dense(Enemy, Transform)
    const { hp } = world.columns(Enemy, 'read')
    const { position } = world.columns(Transform, 'read')
    let best = -Infinity
    let lane = { dx: 0, dz: 1 }
    for (let i = 0; i < 36; i++) {
      const angle = (i / 36) * Math.PI * 2
      const dx = Math.sin(angle)
      const dz = Math.cos(angle)
      const floor = groundAt(dx, dz, 3.7) ?? top(0)
      let score = (top(home.height) - floor) * 0.3
      for (const index of foes) {
        if (world.dying[index] || hp[index] <= 0) continue
        const x = position[index * 3] - home.x
        const z = position[index * 3 + 2] - home.z
        const ahead = x * dx + z * dz
        if (ahead < launchDistance - radius) continue
        const across = (x * dz - z * dx) / (radius + 0.4)
        score += Math.max(0, 1 - across * across)
      }
      if (score > best) {
        best = score
        lane = { dx, dz }
      }
    }
    return lane
  }

  world.listen(WaveStarted, () => {
    if (world.get(Running) && !world.get(Over)) world.set(BoulderReady, 1)
  })
  world.listen(Cleared, () => world.set(BoulderReady, 0))
  world.listen(Ended, () => world.set(BoulderReady, 0))

  world.on(DropBoulder, () => {
    if (!world.get(BoulderReady) || !world.get(Running) || world.get(Over)) return
    const { dx, dz } = aim()
    world.set(BoulderReady, 0)
    world.spawn(
      Boulder({
        dx,
        dz,
        distance: launchDistance,
        speed: 0.85,
        fall: 0,
        angle: 0,
        dustAt: launchDistance,
        landed: false,
        sinking: false,
        wave: world.get(Wave),
        struck: new Set(),
      }),
      Transform({
        position: [
          home.x + dx * launchDistance,
          top(home.height) + radius + 2.65,
          home.z + dz * launchDistance,
        ],
      }),
      Model({ mesh: boulderMesh }),
    )
  })

  function crush(rock: Rock, from: Vec3, x: number, y: number, z: number) {
    const { position, scale } = world.columns(Transform, 'read')
    const { hp, kind } = world.columns(Enemy, 'read')
    for (const index of world.dense(Enemy, Transform)) {
      if (world.dying[index] || hp[index] <= 0) continue
      const id = world.idOf(index)
      if (rock.struck.has(id)) continue
      const p = index * 3
      const mid = scale[p + 1] * (kind[index] === 1 ? 0.9 : 0.38)
      // test the enemy's whole step in the boulder's moving frame
      const ax = previous.position[p] - from.x
      const ay = previous.position[p + 1] + mid - from.y
      const az = previous.position[p + 2] - from.z
      const dx = position[p] - x - ax
      const dy = position[p + 1] + mid - y - ay
      const dz = position[p + 2] - z - az
      const lengthSquared = dx * dx + dy * dy + dz * dz
      const t =
        lengthSquared > 0
          ? Math.max(0, Math.min(1, -(ax * dx + ay * dy + az * dz) / lengthSquared))
          : 0
      const reach = radius + scale[p] * 0.58
      if ((ax + dx * t) ** 2 + (ay + dy * t) ** 2 + (az + dz * t) ** 2 > reach ** 2)
        continue
      rock.struck.add(id)
      hit(id, damage, true)
    }
  }

  function scatter(
    x: number,
    y: number,
    z: number,
    count: number,
    power: number,
    wet: boolean,
  ) {
    for (let i = 0; i < count; i++) {
      const angle = (i + world.random()) * ((Math.PI * 2) / count)
      const vx = Math.cos(angle)
      const vz = Math.sin(angle)
      const speed = power * (0.35 + world.random() * 0.65)
      const size = (wet ? 0.075 : 0.11) + world.random() * 0.13
      world.spawn(
        BoulderChip({
          velocity: [vx * speed, (0.45 + world.random() * 0.75) * power, vz * speed],
          life: 0.35 + world.random() * 0.42,
          size,
          wet: wet ? 1 : 0,
        }),
        Transform({
          position: [x + vx * radius * 0.42, y + 0.14, z + vz * radius * 0.42],
          scale: [size, size * (wet ? 2.5 : 0.72), size],
          rotation: Scene.turn(angle, 0.4),
        }),
        Model({
          mesh: chipMesh,
          material: wet ? splashMaterial : debrisMaterial,
          color: wet ? sprayTint : dustTint,
          emissive: wet ? 0.9 : 0,
        }),
      )
    }
  }

  return World.system((world, dt) => {
    const sea = waterLevel(world.get(Tide))
    for (const row of world.query(Boulder, Transform)) {
      const rock = row.get(Boulder)
      const { position, rotation } = row.get(Transform)
      const travel = rock.speed * dt
      rock.distance += travel
      rock.angle += travel / radius
      const x = home.x + rock.dx * rock.distance
      const z = home.z + rock.dz * rock.distance
      if (rock.sinking) {
        rock.speed *= Math.exp(-3.4 * dt)
        rock.fall = Math.max(-5, rock.fall - 6 * dt)
      } else {
        rock.fall -= 20 * dt
      }
      let y = position.y + rock.fall * dt
      if (rock.sinking) {
        if (y < sea - radius - 0.22) {
          world.despawn(row.id)
          continue
        }
      } else {
        const ground = groundAt(rock.dx, rock.dz, rock.distance)
        if (ground !== undefined && y <= ground + radius) {
          y = ground + radius
          rock.fall = 0
          const ahead = groundAt(rock.dx, rock.dz, rock.distance + 1.25) ?? top(0)
          rock.speed = Math.min(11, rock.speed + (4.2 + (ground - ahead) * 5) * dt)
          if (rock.distance >= rock.dustAt) {
            const wet = ground < sea
            if (!rock.landed) rock.speed = Math.max(2.25, rock.speed)
            scatter(
              x,
              wet ? sea : ground,
              z,
              rock.landed ? 3 : 14,
              rock.landed ? 2.5 : 4.1,
              wet,
            )
            rock.landed = true
            rock.dustAt = rock.distance + 1.25
          }
        }
        if (!world.get(Over) && rock.wave === world.get(Wave))
          crush(rock, position, x, y, z)
        if (ground === undefined && y <= sea + radius) {
          rock.sinking = true
          rock.fall = Math.max(-4.6, Math.min(-1.8, rock.fall))
          scatter(x, sea, z, 24, 6.9, true)
          world.spawn(
            BoulderFoam(),
            Transform({ position: [x, sea + 0.15, z], scale: [0.65, 1, 0.65] }),
            Model({
              mesh: splashMesh,
              material: splashMaterial,
              color: foamTint,
              emissive: 0.6,
            }),
          )
        }
      }
      position.set(x, y, z)
      const spin = Math.sin(rock.angle / 2)
      rotation.set(rock.dz * spin, 0, -rock.dx * spin, Math.cos(rock.angle / 2))
    }
    for (const row of world.query(BoulderChip, Transform, Model)) {
      const chip = row.get(BoulderChip)
      chip.age += dt
      const t = chip.age / chip.life
      const { position, scale } = row.get(Transform)
      if (t >= 1 || (chip.wet && position.y < sea)) {
        world.despawn(row.id)
        continue
      }
      const { velocity } = chip
      velocity.y -= (chip.wet ? 15 : 8) * dt
      position.set(
        position.x + velocity.x * dt,
        position.y + velocity.y * dt,
        position.z + velocity.z * dt,
      )
      const size = chip.size * (chip.wet ? 1 - t * 0.6 : 1 + t * 0.8)
      scale.set(size, size * (chip.wet ? 2.5 : 0.72), size)
      row.get(Model).color.w = (1 - t) ** 2
    }
    for (const row of world.query(BoulderFoam, Transform, Model)) {
      const foam = row.get(BoulderFoam)
      foam.age += dt
      const t = foam.age / 0.85
      if (t >= 1) {
        world.despawn(row.id)
        continue
      }
      const { position, scale } = row.get(Transform)
      const size = 0.65 + 2.8 * (1 - (1 - t) ** 2)
      position.y = sea + 0.15
      scale.set(size, 1, size)
      row.get(Model).color.w = 0.85 * (1 - t) ** 2
    }
  })
}

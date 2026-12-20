import { Input, Scene, World } from 'one/game'
import { enemyMeshes, materials, meshes, spawnMote, stepMote, towerMeshes } from './art'
import * as C from './components'
import { makeIsland, routeCosts, tileAt, top, waterLevel } from './island'
import { routeInBackground } from './route'
import {
  clearReward,
  enemies,
  levelScale,
  towers,
  upgradeCost,
  waveHp,
  waves,
} from './rules'
import { installSound } from './sound'

const {
  Transform,
  Model,
  Pickable,
  Accessible,
  PointLight,
  SpotLight,
  DirectionalLight,
  Shadow,
  ShadowBounds,
  PerspectiveCamera,
  Volume,
  Sky,
  Ambient,
  Fog,
  Exposure,
  Bloom,
  Tonemap,
  PlanarReflection,
  NoShadowCast,
  Hidden,
  Billboard,
  PointerTarget,
  PointerBackground,
  color,
  aim,
  turn,
} = Scene

type Rgb = [number, number, number]
const rgb = (hex: string): Rgb => {
  const [r, g, b] = color(hex)
  return [r, g, b]
}
const day = {
  horizon: rgb('#46566e'),
  zenith: rgb('#233148'),
  mist: rgb('#667e99'),
  sun: rgb('#ffc995'),
}
const dark = {
  horizon: rgb('#16233a'),
  zenith: rgb('#050a16'),
  mist: rgb('#1b2a40'),
  sun: rgb('#7f9fd6'),
}
const mixChannel = (a: number, b: number, t: number) => a + (b - a) * t

export const towerSpec = (kind: number) => towers[C.towerKinds[kind]]
export const enemySpec = (kind: number) => enemies[C.enemyKinds[kind]]
const barHeight = [0.7, 1.35, 1.25, 1.6]
const bodyHeight = [0.23, 0.9, 0.5, 0.62]
const enemySize = [0.57, 0.6, 0.89, 1.08]
const towerSize = 1.18
/** radians of gait per unit walked, and how high each step lifts */
const strides = [9, 0, 5, 2.5]
const bounces = [0.07, 0, 0.1, 0.05]
/** walkers turn on a circle this wide; tiles are 1.73 apart */
const turnRadius = 0.45
/** the beam lights a wedge this wide, widening with distance, out to `beamReach` */
const beamSpread = 0.17
const beamReach = 17
/** how far the beam tips down toward the sea by night, and by day when it only sweeps the horizon */
const nightPitch = 0.38
const dayPitch = 0.1
/** the beam's damage per second to what it holds; fog wisps burn away fastest */
const scorch = [6, 16, 4, 3]
/** the nights after which the sea comes up a step and drowns the low ground */
const tideRises = [1, 4, 7]
/** how near a waypoint counts as there; wider than the turn so nothing circles it */
const reached = 0.5

const wrap = (angle: number) => angle - Math.round(angle / (Math.PI * 2)) * Math.PI * 2
/** 0 to 1 with a little overshoot, for things that pop into place */
function backOut(t: number) {
  if (t >= 1) return 1
  const u = t - 1
  return 1 + 2.70158 * u * u * u + 1.70158 * u * u
}
const sparkColor = ['#e8604c', '#bff6ff', '#6fbf4f', '#4f86c6']
const duskWater = color('#0b3840')
const nightWater = color('#04101c')
const impactTint = color('#ffdd9e', 0.86)
const rangeTint = color('#fff3b0', 0.85)
const exhaustTint = color('#ff8d39', 0.95)
const blastTint = color('#ffb768', 0.92)
const shockTint = color('#ff8a38')
const cinderTint = color('#ffad51')
const casualtyTint = sparkColor.map((tint) => color(tint))

/**
 * a whole game of Tidekeep: the island, its systems and the commands the screen sends.
 * `showcase` is the title screen: a kept island at night, the beam sweeping as the camera circles
 */
export function createTidekeep({
  level,
  seed,
  showcase = false,
}: {
  level: number
  seed: number
  showcase?: boolean
}) {
  const world = World.create({ seed, capacity: 1024 })
  world.use(Scene.defaults())
  const island = makeIsland(() => world.random())
  const { tiles, center } = island

  const camera = world.spawn(
    Transform(),
    PerspectiveCamera({ fov: 0.95, near: 0.1, far: 300 }),
  )
  world.use(
    Scene.orbitControls(camera, {
      target: [0, -2.6, 0],
      azimuth: 1.04,
      polar: 0.92,
      radius: 40.5,
      radiusRange: [12, 55],
      polarRange: [0.35, 1.25],
      autoRotate: showcase ? 0.07 : 0,
    }),
  )

  const sun = world.spawn(
    Transform({ rotation: aim([0.68, -0.44, 0.59]) }),
    DirectionalLight({ color: day.sun, illuminance: 24_000, angularSize: 0.0093 }),
    Shadow({ size: 2048, update: 'moved' }),
    ShadowBounds({ center: [0, 1, 0], radius: 12 }),
  )

  const lookVolume = world.spawn(
    Volume(),
    Sky({ horizon: day.horizon, zenith: day.zenith, clouds: 0.6 }),
    Ambient({ intensity: 3_200, hemisphere: true }),
    Fog({
      color: day.mist,
      near: 44,
      far: 82,
      density: 0.22,
      height: 1.25,
      falloff: 0.48,
    }),
    Exposure({ ev100: 10.6 }),
    Bloom({ intensity: 0.24, threshold: 0.85, knee: 0.45 }),
    Tonemap({ curve: 'aces' }),
  )

  const reflection = world.spawn(
    Transform({ position: [0, waterLevel(0), 0] }),
    PlanarReflection({ scale: 0.5 }),
  )
  const towerAt = new Map<number, number>()
  const schedule: { at: number; kind: number; gate: number }[] = []
  let revision = 0
  let previewTower = 0
  let previewUntil = 0
  const difficulty = levelScale(level)
  const burnRate = Math.sqrt(difficulty)

  const blocked = () =>
    [...towerAt]
      .filter(([, id]) => towerSpec(world.entity(id).get(C.Tower).kind).blocks)
      .map(([tile]) => tile)
  const routeInput = () => ({
    tiles,
    center,
    tide: world.get(C.Tide),
    blocked: blocked(),
  })
  world.set(C.Routes, routeCosts(routeInput()))

  // the map changed: recompute the route field off the main thread and apply the newest answer
  function reroute() {
    world.emit(C.RouteNeeded, { revision: ++revision, input: routeInput() })
  }
  world.listen(C.RouteNeeded, ({ revision, input }) => {
    void routeInBackground(input).then((costs) =>
      world.send(C.Route, { revision, costs }),
    )
  })
  world.on(C.Route, (route) => {
    if (route.revision === revision) world.set(C.Routes, route.costs)
  })

  // the island
  for (const tile of tiles) {
    const height = top(tile.height)
    world.spawn(
      C.Tile({ index: tile.index }),
      Transform({ position: [tile.x, 0, tile.z], scale: [1, height, 1] }),
      Model({
        mesh: tile.gate ? meshes.reef : tile.height <= 1 ? meshes.sand : meshes.grass,
        material: materials.terrain,
      }),
      Pickable({ radius: 0.86, height: 1 }),
    )
    if (tile.rock)
      world.spawn(
        Transform({
          position: [tile.x, height, tile.z],
          rotation: turn(world.random() * 6.28),
        }),
        Model({ mesh: meshes.rock }),
      )
    if (tile.gate) {
      world.spawn(
        Transform({
          position: [tile.x, height, tile.z],
          rotation: turn(Math.atan2(tile.x, tile.z) + Math.PI / 2),
        }),
        Model({ mesh: meshes.gate }),
      )
      world.spawn(
        C.Portal(),
        Transform({ position: [tile.x, height + 0.05, tile.z] }),
        Model({ mesh: meshes.portal, material: materials.glow, emissive: 1.5 }),
      )
    }
  }
  const home = tiles[center]
  const deck = top(home.height)
  world.spawn(
    Transform({ position: [home.x, deck, home.z] }),
    Model({ mesh: meshes.lighthouse }),
  )
  world.spawn(
    C.Lamp(),
    Transform({ position: [home.x, deck + 2.55, home.z] }),
    Model({ mesh: meshes.lamp, material: materials.glow, emissive: 2 }),
    PointLight({ color: [1, 0.8, 0.5], intensity: 12_000, range: 7 }),
  )
  // the keeper's beam: a real spot light, so towers and creatures throw long shadows across the island
  const beam = world.spawn(
    C.Beam(),
    Transform({ position: [home.x, deck + 2.76, home.z], rotation: turn(0, dayPitch) }),
    Model({ mesh: meshes.beam, material: materials.beam, color: [1, 0.9, 0.72, 0.2] }),
    SpotLight({
      color: [1, 0.86, 0.62],
      intensity: 0,
      range: beamReach + 8,
      radius: 0.3,
      inner: beamSpread * 0.55,
      outer: beamSpread * 1.15,
    }),
    Shadow({ size: 1024, softness: 1.5 }),
    NoShadowCast(),
  )
  const motes = world.spawn(
    Transform({ position: [home.x, deck + 2.76, home.z] }),
    Scene.Particles({
      material: materials.mote,
      maxCount: 320,
      rate: 90,
      lifetime: 3.2,
      spawn: spawnMote,
      step: stepMote,
    }),
    Hidden(),
    NoShadowCast(),
  )
  let beamYaw = 0
  let beamGoal = 0
  let clock = 0
  let steeredAt = -Infinity
  let beamPitch = dayPitch
  // by night every drag steers the beam, so the camera holds still while the keeper works
  const steering = world.spawn(PointerTarget(), PointerBackground(), Hidden())
  world.spawn(
    C.Water(),
    Transform({ position: [0, waterLevel(0), 0] }),
    Model({ mesh: meshes.water, material: materials.water, color: duskWater }),
    NoShadowCast(),
  )
  const floor = world.spawn(
    Transform(),
    Model({ mesh: meshes.floor, material: materials.floor }),
    NoShadowCast(),
  )
  const range = world.spawn(
    C.RangeRing(),
    Hidden(),
    Transform(),
    Model({ mesh: meshes.ring, material: materials.ring, color: rangeTint }),
  )

  // rules the commands share

  const flooded = (tile: number) =>
    !tiles[tile].gate && tiles[tile].height < world.get(C.Tide)

  /** every gate still reaches the lighthouse and no walker is sealed in */
  function leavesAWay(wall: number) {
    const reach = new Uint8Array(tiles.length)
    reach[center] = 1
    const open = [center]
    const closed = new Set([...blocked(), wall])
    while (open.length) {
      const at = open.pop()!
      for (const next of tiles[at].neighbors)
        if (!reach[next] && !tiles[next].rock && !closed.has(next)) {
          reach[next] = 1
          open.push(next)
        }
    }
    if (!island.gates.every((gate) => reach[gate])) return false
    for (const row of world.query(C.Enemy, Transform, World.Not(C.Flying))) {
      const position = row.get(Transform).position
      const here = tileAt(island, position.x, position.z)
      const target = row.get(C.Enemy).target
      if (here === wall || target === wall || (here !== undefined && !reach[here]))
        return false
    }
    return true
  }

  function canBuild(tile: number, kind: number) {
    const spec = towerSpec(kind)
    if (
      tile === center ||
      tiles[tile].gate ||
      tiles[tile].rock ||
      flooded(tile) ||
      towerAt.has(tile)
    )
      return false
    if (world.get(C.Coins) < spec.cost) return false
    return !spec.blocks || leavesAWay(tile)
  }

  function focus(tower: number) {
    if (!world.alive(tower)) return world.set(C.Focus, null)
    const { kind, level } = world.entity(tower).get(C.Tower)
    world.set(C.Focus, { tower, kind, level })
  }

  function build(tile: number, kind: number) {
    const spec = towerSpec(kind)
    const at = tiles[tile]
    const ground = top(at.height)
    const art = towerMeshes[kind]
    const head =
      art.head === undefined
        ? 0
        : world.spawn(
            Transform({
              position: [at.x, ground + (kind === 3 ? 1.1 : 0.8), at.z],
              scale: [0, 0, 0],
            }),
            Model({
              mesh: art.head,
              material: kind === 0 ? materials.glow : materials.solid,
              emissive: kind === 0 ? 1.2 : 0,
            }),
          )
    const id = world.spawn(
      C.Tower({ kind, tile, spent: spec.cost, head, reach: rangeOf(tile, kind, 1) }),
      Transform({ position: [at.x, ground, at.z], scale: [0, 0, 0] }),
      Model({ mesh: art.base }),
      Pickable({ radius: 0.55, height: 1.5 }),
      Accessible({ label: `${spec.name}, level 1` }),
      kind === 0 && PointLight({ color: [1, 0.75, 0.4], intensity: 7_200, range: 3 }),
    )
    towerAt.set(tile, id)
    previewTower = id
    previewUntil = world.time + 1.5
    world.set(C.Coins, world.get(C.Coins) - spec.cost)
    if (spec.blocks) reroute()
    world.emit(C.Built, { kind })
  }

  function removeTower(id: number) {
    const tower = world.entity(id).get(C.Tower)
    towerAt.delete(tower.tile)
    if (tower.head) world.despawn(tower.head)
    world.despawn(id)
    if (world.get(C.Focus)?.tower === id) world.set(C.Focus, null)
  }

  function tap(tile: number) {
    const existing = towerAt.get(tile)
    if (existing !== undefined) {
      focus(existing)
      return world.emit(C.Focused, {})
    }
    world.set(C.Focus, null)
    const kind = world.get(C.BuildSelection)
    if (kind < 0) return
    if (canBuild(tile, kind)) build(tile, kind)
    else world.emit(C.Rejected, {})
  }

  function aimBeam(ray: { origin: number[]; direction: number[] }, point?: number[]) {
    let x: number
    let z: number
    if (point) [x, , z] = point
    else {
      // no hit: follow the ray down to the sea
      const [ox, oy, oz] = ray.origin
      const [dx, dy, dz] = ray.direction
      const t = dy < -0.01 ? (oy - waterLevel(world.get(C.Tide))) / -dy : 60
      x = ox + dx * t
      z = oz + dz * t
    }
    if (Math.hypot(x - home.x, z - home.z) > 0.6) {
      beamGoal = Math.atan2(x - home.x, z - home.z)
      steeredAt = clock
    }
  }

  // a tap builds or inspects; by night, touching anywhere also turns the beam there
  let down: { id: number; x: number; y: number; entity: number } | null = null
  const input = World.system(
    (world) => {
      const steer = world.get(C.Running)
      // a keyboard picks towers with 1 to 4 and brings the night with space
      for (const key of world.read(Input.Key)) {
        if (key.phase !== 'down' || key.repeat) continue
        const kind = ['Digit1', 'Digit2', 'Digit3', 'Digit4'].indexOf(key.code)
        if (kind >= 0)
          world.set(C.BuildSelection, world.get(C.BuildSelection) === kind ? -1 : kind)
        else if (key.code === 'Space') world.send(C.SendWave, {})
      }
      for (const e of world.read(Scene.Pointer)) {
        const [x, y] = e.viewport
        if (steer && e.phase !== 'up' && e.phase !== 'cancel')
          aimBeam(e.ray, e.hit?.point)
        if (e.phase === 'down') {
          down = down ? null : { id: e.pointerId, x, y, entity: e.hit?.entity ?? 0 }
        } else if (!down || down.id !== e.pointerId) continue
        else if (e.phase === 'cancel' || Math.hypot(x - down.x, y - down.y) >= 10)
          down = null
        else if (e.phase === 'up') {
          const entity = down.entity
          down = null
          if (entity && world.alive(entity)) {
            const hit = world.entity(entity)
            if (hit.has(C.Tower)) {
              tap(hit.get(C.Tower).tile)
              continue
            }
            if (hit.has(C.Tile)) {
              tap(hit.get(C.Tile).index)
              continue
            }
          }
          world.set(C.Focus, null)
          previewUntil = 0
        }
      }
    },
    { schedule: World.Schedule.PreUpdate },
  )
  if (!showcase) world.systems(input)

  world.on(C.Upgrade, ({ tower: id }) => {
    if (!world.alive(id)) return
    const tower = world.entity(id).get(C.Tower)
    const cost = upgradeCost(C.towerKinds[tower.kind], tower.level)
    if (tower.level >= 3 || world.get(C.Coins) < cost) return world.emit(C.Rejected, {})
    world.set(C.Coins, world.get(C.Coins) - cost)
    tower.spent += cost
    tower.level++
    tower.reach = rangeOf(tower.tile, tower.kind, tower.level)
    world
      .entity(id)
      .get(Accessible).label = `${towerSpec(tower.kind).name}, level ${tower.level}`
    tower.pop = 0
    focus(id)
    world.emit(C.Upgraded, { level: tower.level })
  })

  world.on(C.Sell, ({ tower: id }) => {
    if (!world.alive(id)) return
    const { spent, kind } = world.entity(id).get(C.Tower)
    world.set(C.Coins, world.get(C.Coins) + Math.floor(spent * 0.7))
    removeTower(id)
    if (towerSpec(kind).blocks) reroute()
  })

  world.on(C.SendWave, () => {
    const wave = world.get(C.Wave)
    if (world.get(C.Running) || world.get(C.Over) || wave + 1 >= waves.length) return
    world.set(C.Wave, wave + 1)
    world.set(C.Running, 1)
    let gate = 0
    for (const { kind, count, delay, every, pack } of waves[wave + 1])
      for (let i = 0; i < count; i++)
        schedule.push({
          at:
            world.time + (delay ?? 0) + Math.floor(i / pack) * every + (i % pack) * 0.026,
          kind: C.enemyKinds.indexOf(kind),
          gate: gate++ % island.gates.length,
        })
    schedule.sort((a, b) => a.at - b.at)
    world.set(C.WaveSize, schedule.length)
    world.set(C.Remaining, schedule.length)
    world.remove(steering, Hidden)
    world.set(C.Focus, null)
    world.emit(C.WaveStarted, { wave: wave + 1 })
  })

  // systems, in the order they run each tick

  const spawnWaves = World.system((world) => {
    if (world.get(C.Over)) return
    // the title's sea is never empty: a small pack comes ashore every few seconds
    if (showcase && !schedule.length)
      for (let i = 0; i < 8; i++)
        schedule.push({
          at: world.time + 3 + i * 0.3,
          kind: i % 3 ? 0 : 1,
          gate: Math.floor(world.time / 3) % island.gates.length,
        })
    while (schedule.length && schedule[0].at <= world.time) {
      const { kind, gate } = schedule.shift()!
      if (kind === 3) world.emit(C.Risen, {})
      const spec = enemySpec(kind)
      const start = tiles[island.gates[gate]]
      const hp = spec.hp * waveHp(world.get(C.Wave)) * difficulty
      const bar =
        kind >= 2
          ? world.spawn(
              Hidden(),
              Billboard(),
              Transform(),
              Model({ mesh: meshes.bar, material: materials.health }),
              NoShadowCast(),
            )
          : 0
      const heading = Math.atan2(-start.x, -start.z)
      const lane = kind === 3 ? 0 : (world.random() - 0.5) * 1.19
      const stride = kind === 3 ? 1 : 0.8 + world.random() * 0.41
      world.spawn(
        C.Enemy({
          kind,
          hp,
          max: hp,
          target: spec.flies ? center : start.index,
          bar,
          phase: world.random() * 6,
          heading,
          lane,
          stride,
          // it rises out of the water as it grows in
          lift: (spec.flies ? 1.2 : top(0)) - 0.6,
        }),
        Transform({
          position: [
            start.x + Math.cos(heading) * lane,
            (spec.flies ? 1.2 : top(0)) - 0.6,
            start.z - Math.sin(heading) * lane,
          ],
          rotation: turn(heading),
          scale: [0, 0, 0],
        }),
        Model({ mesh: enemyMeshes[kind] }),
        spec.flies && C.Flying(),
      )
    }
  })

  /** the neighbour that costs least to the lighthouse, skipping walls built since the field was made */
  function downhill(at: number) {
    const costs = world.get(C.Routes)
    let best = at
    let bestCost = costs[at] < 0 ? Infinity : costs[at]
    for (const next of tiles[at].neighbors) {
      const cost = costs[next]
      if (cost < 0 || cost >= bestCost || tiles[next].rock) continue
      const tower = towerAt.get(next)
      if (tower !== undefined && towerSpec(world.entity(tower).get(C.Tower).kind).blocks)
        continue
      best = next
      bestCost = cost
    }
    return best
  }

  // the sideways offset of each lane depends only on the waypoint
  const waypoints = tiles.map(({ x, z }) => {
    const radius = Math.hypot(x, z) || 1
    return { x, z, sideX: -z / radius, sideZ: x / radius }
  })
  const march = World.system((world, dt) => {
    if (world.get(C.Over)) return
    const water = waterLevel(world.get(C.Tide))
    for (const row of world.query(C.Enemy, Transform)) {
      const enemy = row.get(C.Enemy)
      const { position, rotation, scale } = row.get(Transform)
      const spec = enemySpec(enemy.kind)
      const flying = spec.flies
      enemy.slow = Math.max(0, enemy.slow - dt)
      enemy.flash = Math.max(0, enemy.flash - dt * 6)
      enemy.age += dt
      enemy.pace += ((enemy.slow > 0 ? 0.5 : 1) - enemy.pace) * Math.min(1, dt * 8)
      const here = tileAt(island, position.x, position.z)
      const wet = !flying && here !== undefined && flooded(here)
      const speed = spec.speed * 1.7 * (wet ? 1.35 : 1) * enemy.pace * enemy.stride

      let goal = waypoints[enemy.target]
      let dx = goal.x + goal.sideX * enemy.lane - position.x
      let dz = goal.z + goal.sideZ * enemy.lane - position.z
      if (dx * dx + dz * dz < reached * reached) {
        if (enemy.target === center) {
          leak(row.id, spec.leak, enemy.bar)
          if (world.get(C.Over)) return
          continue
        }
        enemy.target = downhill(enemy.target)
        goal = waypoints[enemy.target]
        dx = goal.x + goal.sideX * enemy.lane - position.x
        dz = goal.z + goal.sideZ * enemy.lane - position.z
      }
      const distanceSquared = dx * dx + dz * dz
      let turned = 0
      if (distanceSquared > 0.05 ** 2) {
        // wisps weave on the way in
        const weave =
          flying && distanceSquared > 4 ? Math.sin(enemy.phase * 0.6) * 0.45 : 0
        const error = wrap(Math.atan2(dx, dz) + weave - enemy.heading)
        // the turn rate follows speed, so the path's shape is the same fast or slowed
        const most = (speed / turnRadius) * dt
        turned = Math.max(-most, Math.min(most, error))
        enemy.heading = wrap(enemy.heading + turned)
        // it slows into a sharp turn instead of swinging wide
        const forward = speed * dt * Math.max(0.3, Math.cos(error - turned))
        position.x += Math.sin(enemy.heading) * forward
        position.z += Math.cos(enemy.heading) * forward
        enemy.phase += flying ? dt * 3 : forward * strides[enemy.kind]
      }
      enemy.lean +=
        ((turned / dt) * (flying ? 0.14 : 0.05) - enemy.lean) * Math.min(1, dt * 7)

      const ground = here === undefined ? top(0) : top(tiles[here].height)
      const floor = flying ? Math.max(ground, water) + 0.9 : wet ? water - 0.12 : ground
      enemy.lift += (floor - enemy.lift) * Math.min(1, dt * 10)
      const gait = Math.sin(enemy.phase)
      position.y =
        enemy.lift +
        (flying ? gait * 0.12 : wet ? 0 : Math.abs(gait) * bounces[enemy.kind])

      const [x, y, z, w] = turn(
        enemy.heading + (enemy.kind === 3 ? gait * 0.14 : 0),
        0,
        -enemy.lean + (enemy.kind === 2 ? gait * 0.07 : 0),
      )
      rotation.set(x, y, z, w)
      const size =
        enemySize[enemy.kind] * backOut(enemy.age / 0.45) * (1 + enemy.flash * 0.1)
      const squash = flying ? 0 : Math.sin(enemy.phase * 2) * 0.05
      scale.set(size * (1 - squash / 2), size * (1 + squash), size * (1 - squash / 2))
    }
  })

  function leak(id: number, damage: number, bar: number) {
    world.despawn(id)
    if (bar) world.despawn(bar)
    if (showcase) return
    const lives = Math.max(0, world.get(C.Lives) - damage)
    world.set(C.Lives, lives)
    world.emit(C.Leaked, { damage })
    if (lives === 0) {
      world.set(C.Running, 0)
      world.set(C.Over, 2)
      world.emit(C.Ended, { won: 0 })
    }
  }

  const dealt = (kind: number, damage: number) =>
    Math.max(damage * 0.25, damage - enemySpec(kind).armor)

  function hit(id: number, damage: number, quiet = false, burned = false) {
    if (!world.get(C.Running)) return
    const row = world.entity(id)
    const enemy = row.get(C.Enemy)
    const spec = enemySpec(enemy.kind)
    enemy.hp -= dealt(enemy.kind, damage)
    enemy.flash = 1
    const { position, rotation, scale } = row.get(Transform)
    if (enemy.hp > 0) {
      if (quiet) return
      world.spawn(
        C.Ring({ size: 0.64, life: 0.24 }),
        Transform({
          position: [
            position.x,
            position.y + bodyHeight[enemy.kind] * enemySize[enemy.kind],
            position.z,
          ],
          scale: [0.2, 0.2, 0.2],
        }),
        Model({
          mesh: meshes.ring,
          material: materials.ring,
          color: impactTint,
          emissive: 0.7,
        }),
      )
      return
    }
    const tint = casualtyTint[enemy.kind]
    world.spawn(
      C.Sinking({ size: [scale.x, scale.y, scale.z] }),
      Transform({
        position: [position.x, position.y, position.z],
        rotation: [rotation.x, rotation.y, rotation.z, rotation.w],
        scale: [scale.x, scale.y, scale.z],
      }),
      Model({ mesh: enemyMeshes[enemy.kind] }),
    )
    const particles = enemy.kind === 3 ? 20 : enemy.kind === 2 ? 6 : quiet ? 1 : 2
    for (let i = 0; i < particles + (burned ? 3 : 0); i++) {
      // what the beam burns away goes up as slow embers
      const ember = i >= particles
      const a = world.random() * Math.PI * 2
      const speed = ember ? 0.4 + world.random() * 0.6 : 1.5 + world.random() * 2
      world.spawn(
        C.Spark({
          velocity: [
            Math.cos(a) * speed,
            ember ? 3.2 + world.random() * 1.5 : 2 + world.random() * 3,
            Math.sin(a) * speed,
          ],
          life: ember ? 0.5 + world.random() * 0.3 : enemy.kind < 2 ? 0.32 : 0.64,
        }),
        Transform({
          position: [position.x, position.y + 0.3, position.z],
          rotation: turn(a, a),
          scale: ember ? [0.6, 0.6, 0.6] : [1, 1, 1],
        }),
        Model({
          mesh: meshes.spark,
          material: ember ? materials.ring : materials.glow,
          color: ember ? cinderTint : tint,
          emissive: ember ? 2 : 0.6,
        }),
      )
    }
    if (enemy.kind >= 2)
      world.spawn(
        C.Ring({ size: enemy.kind === 3 ? 4 : 1.2, life: 0.4 }),
        Transform({
          position: [position.x, position.y + 0.2, position.z],
          scale: [0.2, 0.2, 0.2],
        }),
        Model({ mesh: meshes.ring, material: materials.ring, color: [1, 0.95, 0.8, 1] }),
      )
    world.set(C.Coins, world.get(C.Coins) + spec.reward)
    world.set(C.TurnedBack, world.get(C.TurnedBack) + 1)
    if (enemy.bar) world.despawn(enemy.bar)
    world.despawn(id)
    world.emit(C.Killed, { kind: enemy.kind, burned: burned ? 1 : 0 })
  }

  const light = World.system((world, dt) => {
    if (!world.get(C.Running)) return
    const nightfall = world.get(C.Night)
    const sx = Math.sin(beamYaw)
    const sz = Math.cos(beamYaw)
    const lanterns = world.dense(C.Tower, PointLight)
    const { tile, reach } = world.columns(C.Tower, 'read')
    for (const row of world.query(C.Enemy, Transform)) {
      const enemy = row.get(C.Enemy)
      const { position } = row.get(Transform)
      const rx = position.x - home.x
      const rz = position.z - home.z
      const along = rx * sx + rz * sz
      const across = Math.abs(rx * sz - rz * sx)
      const inBeam =
        nightfall > 0.5 &&
        along > 0.4 &&
        along < beamReach &&
        across < 0.6 + along * beamSpread
      let goal = inBeam ? 1 : 1 - nightfall
      if (goal < 0.8) {
        for (const i of lanterns) {
          const at = tiles[tile[i]]
          const dx = position.x - at.x
          const dz = position.z - at.z
          if (dx * dx + dz * dz >= reach[i] * reach[i]) continue
          goal = 0.8
          break
        }
      }
      // light catches at once and lingers a moment after the beam moves on
      enemy.lit += (goal - enemy.lit) * Math.min(1, dt * (goal > enemy.lit ? 14 : 2.5))
      if (inBeam && !world.dying[row.index]) {
        enemy.hp -= scorch[enemy.kind] * dt * burnRate
        enemy.flash = Math.max(enemy.flash, 0.35)
        if (enemy.hp <= 0) hit(row.id, 0, true, true)
      }
    }
  })

  function rangeOf(tile: number, kind: number, level: number) {
    const spec = towerSpec(kind)
    return (
      (spec.splash ?? spec.range * (1 + tiles[tile].height * 0.06)) *
      (1 + (level - 1) * 0.15)
    )
  }

  const fire = World.system((world, dt) => {
    if (world.get(C.Over)) return
    const costs = world.get(C.Routes)
    const foes = world.dense(C.Enemy, Transform)
    const { position: places } = world.columns(Transform, 'read')
    const foe = world.columns(C.Enemy, 'read')
    for (const row of world.query(C.Tower)) {
      const tower = row.get(C.Tower)
      const spec = towerSpec(tower.kind)
      tower.swing = Math.max(0, tower.swing - dt * 2)
      tower.kick = Math.max(0, tower.kick - dt * 5)
      tower.age += dt
      tower.pop += dt
      if (!spec.damage) continue
      tower.cooldown -= dt
      if (spec.splash && tower.cooldown > 0) continue
      const at = tiles[tower.tile]
      const { reach } = tower
      const reachSquared = reach * reach
      const damage = spec.damage * (1 + (tower.level - 1) * 0.6)

      // whoever in reach is closest to the lighthouse and not already doomed by a bolt in flight
      let target = -1
      let best = Infinity
      for (let i = 0; i < foes.length; i++) {
        const e = foes[i]
        if (world.dying[e] || foe.hp[e] <= foe.pending[e]) continue
        // a harpoon cannot aim at what it cannot see; lanterns are light, and the bell rings blind
        if (spec.blast && foe.lit[e] < 0.35) continue
        const x = places[e * 3]
        const z = places[e * 3 + 2]
        const dx = x - at.x
        const dz = z - at.z
        if (dx * dx + dz * dz > reachSquared) continue
        if (spec.splash) {
          target = e
          break
        }
        const left = enemySpec(foe.kind[e]).flies
          ? Math.hypot(x - home.x, z - home.z)
          : (costs[foe.target[e]] ?? 0) + 0.5
        if (left < best) {
          best = left
          target = e
        }
      }
      if (target < 0) continue

      if (spec.splash) {
        tower.cooldown = spec.cooldown
        tower.swing = 1
        world.spawn(
          C.Ring({ size: reach, life: 0.55 }),
          C.BellPulse({ damage, struck: new Set() }),
          Transform({
            position: [at.x, top(at.height) + 0.4, at.z],
            scale: [0.3, 0.3, 0.3],
          }),
          Model({ mesh: meshes.ring, material: materials.ring, color: [1, 0.8, 0.4, 1] }),
        )
        world.emit(C.Pulsed, {})
        continue
      }

      // the head tracks its target all the time and shoots once it is lined up
      const off = wrap(
        Math.atan2(places[target * 3] - at.x, places[target * 3 + 2] - at.z) - tower.aim,
      )
      tower.aim = wrap(tower.aim + Math.max(-12 * dt, Math.min(12 * dt, off)))
      if (tower.cooldown > 0 || Math.abs(off) > 0.3) continue
      tower.cooldown = spec.cooldown
      tower.kick = 1
      world.emit(C.Fired, { kind: tower.kind })
      foe.pending[target] += dealt(foe.kind[target], damage)
      const muzzle = top(at.height) + 0.85 * towerSize
      const targetHeight = bodyHeight[foe.kind[target]] * enemySize[foe.kind[target]]
      const x = at.x + Math.sin(tower.aim) * 0.4
      const z = at.z + Math.cos(tower.aim) * 0.4
      const tx = places[target * 3]
      const ty = places[target * 3 + 1] + targetHeight
      const tz = places[target * 3 + 2]
      world.spawn(
        C.Bolt({
          target: world.idOf(target),
          to: [tx, ty, tz],
          speed: spec.blast ? 13 : 30,
          damage,
          slow: spec.slow ? spec.slow * (1 + (tower.level - 1) * 0.5) : 0,
          blast: spec.blast ? spec.blast * (1 + (tower.level - 1) * 0.12) : 0,
          pathLength: Math.max(0.1, Math.hypot(tx - x, ty - muzzle, tz - z)),
        }),
        Transform({
          position: [x, muzzle, z],
          rotation: turn(tower.aim),
        }),
        Model({
          mesh: spec.blast ? meshes.rocket : meshes.bolt,
          material: materials.glow,
          emissive: spec.blast ? 2.4 : 1.5,
        }),
      )
    }
  })

  /** towers grow in when built, bounce when upgraded, and their heads aim and recoil */
  const poses = World.system((world) => {
    for (const row of world.query(C.Tower, Transform)) {
      const tower = row.get(C.Tower)
      // nothing animates while paused, so a tower built then stands whole at once
      if (world.paused) tower.age = tower.pop = 1
      const upgraded = Math.min(1, tower.pop / 0.35)
      const size =
        towerSize *
        (1 + (tower.level - 1) * 0.12) *
        backOut(tower.age / 0.35) *
        (1 + Math.sin(upgraded * Math.PI) * (1 - upgraded) * 0.3)
      row.get(Transform).scale.set(size, size, size)
      if (!tower.head) continue
      const at = tiles[tower.tile]
      const head = world.entity(tower.head).get(Transform)
      const recoil = tower.kick * tower.kick
      head.scale.set(size, size, size)
      head.position.set(
        at.x - Math.sin(tower.aim) * recoil * 0.16,
        top(at.height) + (tower.kind === 3 ? 1.1 : 0.8) * size,
        at.z - Math.cos(tower.aim) * recoil * 0.16,
      )
      const [x, y, z, w] =
        tower.kind === 3
          ? turn(0, 0, Math.sin(tower.swing * 14) * tower.swing * 0.5)
          : turn(tower.aim, (tower.kind === 1 ? -0.15 : 0) - recoil * 0.22)
      head.rotation.set(x, y, z, w)
    }
  })

  function detonate(x: number, y: number, z: number, radius: number, damage: number) {
    world.emit(C.Exploded, {})
    world.spawn(
      C.Ring({ size: radius * 1.25, life: 0.59 }),
      Transform({ position: [x, y, z], scale: [0.2, 0.2, 0.2] }),
      Model({
        mesh: meshes.ring,
        material: materials.ring,
        color: shockTint,
        emissive: 1.1,
      }),
    )
    world.spawn(
      C.Flash({ size: radius * 0.96 }),
      Transform({ position: [x, y + 0.22, z], scale: [0.2, 0.2, 0.2] }),
      Model({ mesh: meshes.flash, material: materials.flash, color: blastTint }),
      PointLight({ color: [1, 0.43, 0.13], intensity: 42_000, range: radius * 2 }),
    )
    for (let i = 0; i < 11; i++) {
      const angle = i * 2.39996
      const speed = 3.3 + world.random() * 5
      world.spawn(
        C.Spark({
          velocity: [
            Math.cos(angle) * speed,
            2.7 + world.random() * 4,
            Math.sin(angle) * speed,
          ],
          life: 0.38 + world.random() * 0.27,
        }),
        Transform({ position: [x, y + 0.2, z], rotation: turn(angle, 0.4) }),
        Model({
          mesh: meshes.spark,
          material: materials.ring,
          color: cinderTint,
          emissive: 2.3,
        }),
      )
    }
    const foes = world.dense(C.Enemy, Transform)
    const { position } = world.columns(Transform, 'read')
    const { kind } = world.columns(C.Enemy, 'read')
    const radiusSquared = radius * radius
    for (const e of foes) {
      if (world.dying[e]) continue
      const p = e * 3
      const dx = position[p] - x
      const dy = position[p + 1] + bodyHeight[kind[e]] * enemySize[kind[e]] - y
      const dz = position[p + 2] - z
      const distanceSquared = dx * dx + dy * dy + dz * dz
      if (distanceSquared < radiusSquared)
        hit(
          world.idOf(e),
          damage * (1 - (0.46 * Math.sqrt(distanceSquared)) / radius),
          true,
        )
    }
  }

  const effects = World.system((world, dt) => {
    for (const row of world.query(C.Bolt, Transform)) {
      const bolt = row.get(C.Bolt)
      const { position, rotation } = row.get(Transform)
      const tracking = world.alive(bolt.target)
      if (tracking) {
        const target = world.entity(bolt.target)
        const { position: at } = target.get(Transform)
        const { kind } = target.get(C.Enemy)
        bolt.to.set(at.x, at.y + bodyHeight[kind] * enemySize[kind], at.z)
      }
      const dx = bolt.to.x - position.x
      const dy = bolt.to.y - position.y + bolt.lift
      const dz = bolt.to.z - position.z
      const distance = Math.hypot(dx, dy, dz)
      const travel = bolt.speed * dt
      if (distance <= travel) {
        // a bolt whose target died on the way lands where it last saw it
        if (tracking) {
          if (bolt.slow) world.entity(bolt.target).get(C.Enemy).slow = bolt.slow
          const enemy = world.entity(bolt.target).get(C.Enemy)
          enemy.pending = Math.max(0, enemy.pending - dealt(enemy.kind, bolt.damage))
          if (!bolt.blast) hit(bolt.target, bolt.damage)
        }
        if (bolt.blast) detonate(bolt.to.x, bolt.to.y, bolt.to.z, bolt.blast, bolt.damage)
        world.despawn(row.id)
        continue
      }
      const fraction = travel / distance
      const nx = position.x + dx * fraction
      const nz = position.z + dz * fraction
      const lift = bolt.blast
        ? Math.sin(Math.PI * Math.min(1, (distance - travel) / bolt.pathLength)) *
          Math.min(1.1, bolt.pathLength * 0.38)
        : 0
      const ny = position.y + dy * fraction + lift - bolt.lift
      const rise = ny - position.y
      const axis = turn(
        Math.atan2(dx, dz),
        Math.atan2(-rise, Math.hypot(dx, dz) * fraction),
      )
      if (bolt.blast) {
        const length = Math.hypot(nx - position.x, rise, nz - position.z) * 1.18
        world.spawn(
          C.Streak({ length }),
          Transform({
            position: [
              (position.x + nx) * 0.5,
              (position.y + ny) * 0.5,
              (position.z + nz) * 0.5,
            ],
            scale: [1, 1, length],
            rotation: axis,
          }),
          Model({
            mesh: meshes.streak,
            material: materials.ring,
            color: exhaustTint,
            emissive: 1.75,
          }),
        )
      }
      bolt.lift = lift
      position.set(nx, ny, nz)
      rotation.set(...axis)
    }
    for (const row of world.query(C.Streak, Transform, Model)) {
      const streak = row.get(C.Streak)
      streak.age += dt
      const t = streak.age / 0.22
      if (t >= 1) {
        world.despawn(row.id)
        continue
      }
      const width = 1 - t * 0.75
      row.get(Transform).scale.set(width, width, streak.length)
      row.get(Model).color.w = (1 - t) ** 2
    }
    for (const row of world.query(C.Flash, Transform, Model, PointLight)) {
      const flash = row.get(C.Flash)
      flash.age += dt
      const t = flash.age / 0.41
      if (t >= 1) {
        world.despawn(row.id)
        continue
      }
      const size = flash.size * (0.25 + 0.75 * (1 - (1 - t) ** 3))
      row.get(Transform).scale.set(size, size * 0.7, size)
      row.get(Model).color.w = (1 - t) ** 3
      row.get(PointLight).intensity = 42_000 * (1 - t) ** 2
    }
    for (const row of world.query(C.Spark, Transform)) {
      const spark = row.get(C.Spark)
      spark.age += dt
      spark.velocity.y -= 9 * dt
      const { position, scale } = row.get(Transform)
      position.set(
        position.x + spark.velocity.x * dt,
        position.y + spark.velocity.y * dt,
        position.z + spark.velocity.z * dt,
      )
      const size = Math.max(0, 1 - spark.age / spark.life)
      scale.set(size, size, size)
      if (spark.age >= spark.life) world.despawn(row.id)
    }
    for (const row of world.query(C.Sinking, Transform)) {
      const sink = row.get(C.Sinking)
      sink.age += dt
      const t = Math.min(1, sink.age / 0.28)
      const { position, scale } = row.get(Transform)
      position.y -= dt * t * 2
      const shrink = 1 - t * t
      scale.set(sink.size.x * shrink, sink.size.y * shrink * shrink, sink.size.z * shrink)
      if (t >= 1) world.despawn(row.id)
    }
    for (const row of world.query(C.Ring, Transform, Model)) {
      const ring = row.get(C.Ring)
      const { position, scale } = row.get(Transform)
      const inner = ring.age > 0 ? scale.x : 0
      ring.age += dt
      const t = Math.min(1, ring.age / ring.life)
      const size = 0.2 + (ring.size - 0.2) * (1 - (1 - t) ** 3)
      scale.set(size, 1, size)
      row.get(Model).color.w = 1 - t
      if (row.has(C.BellPulse)) {
        const { damage, struck } = row.get(C.BellPulse)
        const before = world.interpolate(Transform).position
        for (const foe of world.query(C.Enemy, Transform)) {
          if (struck.has(foe.id)) continue
          const at = foe.get(Transform).position
          const previousX = before[foe.index * 3] - position.x
          const previousZ = before[foe.index * 3 + 2] - position.z
          const dx = at.x - position.x
          const dz = at.z - position.z
          if (
            previousX * previousX + previousZ * previousZ < inner * inner ===
            dx * dx + dz * dz <= size * size
          )
            continue
          struck.add(foe.id)
          hit(foe.id, damage, true)
        }
      }
      if (t >= 1) world.despawn(row.id)
    }
  })

  const bars = World.system((world) => {
    for (const row of world.query(C.Enemy, Transform, Model)) {
      const enemy = row.get(C.Enemy)
      const { position } = row.get(Transform)
      // a lit creature glows faintly so it reads against the dark sea
      row.get(Model).emissive = Math.max(enemy.flash * 1.7, enemy.lit * 0.22)
      if (!enemy.bar) continue
      const health = Math.max(0, enemy.hp / enemy.max)
      const shown = health < 1 && enemy.lit > 0.3
      if (shown === world.has(enemy.bar, Hidden)) {
        if (shown) world.remove(enemy.bar, Hidden)
        else world.add(enemy.bar, Hidden())
      }
      if (!shown) continue
      const bar = world.entity(enemy.bar)
      const transform = bar.get(Transform)
      transform.position.set(
        position.x,
        enemy.lift + barHeight[enemy.kind] * enemySize[enemy.kind],
        position.z,
      )
      transform.scale.set(health, 1, 1)
      bar.get(Model).color.set(1 - health, 0.4 + health * 0.65, 0.36, 1)
    }
  })

  const scenery = World.system((world, dt) => {
    // night falls over a couple of seconds when a wave is sent, and dawn breaks when it is cleared
    // a lost game stays in the dark
    const over = world.get(C.Over)
    const goal = showcase || over === 2 || (world.get(C.Running) && !over) ? 1 : 0
    const previous = world.get(C.Night)
    const night =
      previous +
      Math.sign(goal - previous) * Math.min(Math.abs(goal - previous), dt * 0.55)
    if (night !== previous) world.set(C.Night, night)
    const dusk = night * night * (3 - 2 * night)
    // the beam sweeps like any lighthouse; by night a touch takes it, and it holds there a moment after
    clock += dt
    if (goal && !showcase && !over && clock - steeredAt < 2.5) {
      const error = wrap(beamGoal - beamYaw)
      beamYaw = wrap(
        beamYaw + Math.sign(error) * Math.min(Math.abs(error) * 9 * dt, 4.2 * dt),
      )
    } else beamYaw = beamGoal = wrap(beamYaw + dt * (showcase ? 0.5 : 0.9))
    beamPitch += ((goal ? nightPitch : dayPitch) - beamPitch) * Math.min(1, dt * 2.5)
    const keeper = world.entity(beam)
    keeper.get(Transform).rotation.set(...turn(beamYaw, beamPitch))
    world
      .entity(motes)
      .get(Transform)
      .rotation.set(...turn(beamYaw, beamPitch))
    if (dusk > 0.3 === world.has(motes, Hidden)) {
      if (dusk > 0.3) world.remove(motes, Hidden)
      else world.add(motes, Hidden())
    }
    // the light falters as the island takes damage
    const lives = world.get(C.Lives)
    const strength = lives ? 0.45 + 0.55 * (lives / 100) : 0
    keeper.get(Model).color.w = (0.16 + dusk * 0.12) * Math.min(1, strength * 2)
    keeper.get(SpotLight).intensity = dusk * 900_000 * strength
    for (const row of world.query(C.Lamp, PointLight, Model)) {
      row.get(PointLight).intensity = (12_000 + dusk * 30_000) * strength
      const glow = 0.25 + 0.75 * Math.min(1, strength * 2)
      row.get(Model).color.set(glow, glow, glow, 1)
      row.get(Model).emissive = 2 * glow
    }
    // lanterns are the island's other light: their pools swell as night falls
    for (const row of world.query(C.Tower, PointLight)) {
      const tower = row.get(C.Tower)
      const light = row.get(PointLight)
      light.intensity = (7_200 + dusk * 26_000) * (1 + (tower.level - 1) * 0.3)
      light.range = tower.reach * (1 + dusk * 0.4)
    }
    for (const row of world.query(C.Portal, Transform)) {
      const pulse = 1 + Math.sin(world.time * 3) * 0.08
      row.get(Transform).scale.set(pulse, 1, pulse)
    }
    let seaY = waterLevel(world.get(C.Tide))
    for (const row of world.query(C.Water, Transform, Model)) {
      const position = row.get(Transform).position
      position.y += (waterLevel(world.get(C.Tide)) - position.y) * Math.min(1, dt * 1.5)
      seaY = position.y
      row
        .get(Model)
        .color.set(
          mixChannel(duskWater[0], nightWater[0], dusk),
          mixChannel(duskWater[1], nightWater[1], dusk),
          mixChannel(duskWater[2], nightWater[2], dusk),
          1,
        )
    }
    world.entity(reflection).get(Transform).position.y = seaY
    const sky = world.entity(lookVolume).get(Sky)
    sky.horizon.set(
      mixChannel(day.horizon[0], dark.horizon[0], dusk),
      mixChannel(day.horizon[1], dark.horizon[1], dusk),
      mixChannel(day.horizon[2], dark.horizon[2], dusk),
    )
    sky.zenith.set(
      mixChannel(day.zenith[0], dark.zenith[0], dusk),
      mixChannel(day.zenith[1], dark.zenith[1], dusk),
      mixChannel(day.zenith[2], dark.zenith[2], dusk),
    )
    const fog = world.entity(lookVolume).get(Fog)
    fog.color.set(
      mixChannel(day.mist[0], dark.mist[0], dusk),
      mixChannel(day.mist[1], dark.mist[1], dusk),
      mixChannel(day.mist[2], dark.mist[2], dusk),
    )
    fog.density = mixChannel(0.06, 0.22, dusk)
    // eyes adjust: the night opens up a little, so lamplight blooms
    world.entity(lookVolume).get(Exposure).ev100 = 10.6 - dusk * 0.8
    world.entity(lookVolume).get(Ambient).intensity = 3_200 * (1 - dusk * 0.74)
    sky.clouds = 0.6 * (1 - dusk)
    // the seabed is unlit, so it dims with the sky
    const bed = 1 - dusk * 0.78
    world
      .entity(floor)
      .get(Model)
      .color.set(bed, bed, bed * 1.05, 1)
    const dl = world.entity(sun).get(DirectionalLight)
    dl.color.set(
      mixChannel(day.sun[0], dark.sun[0], dusk),
      mixChannel(day.sun[1], dark.sun[1], dusk),
      mixChannel(day.sun[2], dark.sun[2], dusk),
    )
    dl.illuminance = 24_000 * (1 - dusk * 0.82)
    const selected =
      world.get(C.Focus)?.tower ?? (world.time < previewUntil ? previewTower : 0)
    const ring = world.entity(range)
    if (selected && world.alive(selected)) {
      const tower = world.entity(selected).get(C.Tower)
      const { reach } = tower
      if (reach) {
        if (world.has(range, Hidden)) world.remove(range, Hidden)
        const at = tiles[tower.tile]
        ring.get(Transform).position.set(at.x, top(at.height) + 0.12, at.z)
        ring.get(Transform).scale.set(reach, 1, reach)
        return
      }
    }
    if (!world.has(range, Hidden)) world.add(range, Hidden())
  })

  function raiseTide() {
    const tide = world.get(C.Tide) + 1
    world.set(C.Tide, tide)
    let drowned = 0
    for (const tile of tiles) {
      if (tile.gate || tile.height !== tide - 1) continue
      const id = towerAt.get(tile.index)
      if (id === undefined) continue
      drowned++
      world.set(
        C.Coins,
        world.get(C.Coins) + Math.floor(world.entity(id).get(C.Tower).spent * 0.3),
      )
      removeTower(id)
    }
    reroute()
    world.emit(C.Flooded, { drowned })
  }

  const progress = World.system((world) => {
    if (!world.get(C.Running)) return
    const remaining = schedule.length + world.count(C.Enemy)
    if (remaining !== world.get(C.Remaining)) world.set(C.Remaining, remaining)
    if (remaining) return
    const wave = world.get(C.Wave)
    world.set(C.Running, 0)
    world.add(steering, Hidden())
    world.set(C.Coins, world.get(C.Coins) + clearReward(wave))
    world.emit(C.Cleared, { wave })
    if (wave + 1 >= waves.length) {
      world.set(C.Over, 1)
      world.emit(C.Ended, { won: 1 })
    } else if (tideRises.includes(wave)) raiseTide()
  })

  world.systems(spawnWaves, march, light, fire, poses, effects, bars, scenery, progress)
  installSound(world, showcase)
  if (showcase) {
    // a keeper has been here a while
    world.set(C.Coins, 10_000)
    const ring = tiles.filter(
      (tile) => Math.hypot(tile.x, tile.z) > 3 && Math.hypot(tile.x, tile.z) < 7.5,
    )
    for (const [i, kind] of [0, 1, 3, 0, 1, 2, 0, 1].entries()) {
      const tile = ring[(i * 7 + 3) % ring.length]
      if (canBuild(tile.index, kind)) build(tile.index, kind)
    }
    world.set(C.Coins, 0)
    previewUntil = 0
  }
  return { world, island, camera }
}

export type Tidekeep = ReturnType<typeof createTidekeep>

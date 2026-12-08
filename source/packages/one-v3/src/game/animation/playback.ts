import { recordOf, touchAsset, type AssetStore } from '../assets'
import { standard } from '../scene/components'
import { sceneHooks } from '../scene/input'
import {
  assetField,
  boolField,
  renderComponent,
  type NumericField,
  type World,
} from '../world'
import { clips, skeletons } from './data'

const f32: NumericField<'f32'> = { type: 'f32' }

export const Skin = /* @__PURE__ */ renderComponent(
  { skeleton: assetField },
  {},
  'Animation.Skin',
)
export const Player = /* @__PURE__ */ renderComponent(
  {
    clip: assetField,
    time: f32,
    speed: f32,
    weight: f32,
    loop: boolField,
    playing: boolField,
  },
  { speed: 1, weight: 1, loop: true, playing: true },
  'Animation.Player',
)
export const Blend = /* @__PURE__ */ renderComponent(
  { to: assetField, duration: f32, elapsed: f32 },
  {},
  'Animation.Blend',
)

type Playback = {
  ready: boolean
  time: number
  activeAssets: Map<number, number>
  resolved: Map<number, number>
  controllers: Map<number, number>
  players: number[]
  words: Uint32Array
  floats: Float32Array
}
const playback = /* @__PURE__ */ new WeakMap<World, Playback>()
export function installAnimation() {
  sceneHooks.late.add(tick)
}

const playerSize = 8
const skinSize = 3
const noPlayer = 0xffffffff
const entityMask = 0xfffff
const emptyAsset = /* @__PURE__ */ new Uint32Array()

function tick(world: World) {
  const native = world.nativeWorld
  if (!native) return
  const players = world.dense(Player)
  const skins = world.dense(Skin)
  let state = playback.get(world)
  if (!players.length && !skins.length && !state) return
  if (!state) {
    const words = new Uint32Array(2)
    state = {
      ready: false,
      time: world.time,
      activeAssets: new Map(),
      resolved: new Map(),
      controllers: new Map(),
      players: [],
      words,
      floats: new Float32Array(words.buffer),
    }
    playback.set(world, state)
    const pending = state
    const ready = () => {
      pending.ready = true
      pending.time = world.time
      const animated = (sceneHooks.animated ??= new WeakSet())
      if (!animated.has(world)) {
        animated.add(world)
        touchAsset(standard)
      }
      world.requestRender()
    }
    const loading = native(6, 0)
    if (loading) {
      void loading.then(ready, (error: unknown) =>
        console.error('one/game animation failed to load', error),
      )
    } else ready()
  }
  if (!state.ready) return
  const { activeAssets, resolved, controllers, players: entities } = state
  resolved.clear()
  controllers.clear()
  entities.length = 0
  const size = 2 + players.length * playerSize + skins.length * skinSize
  if (state.words.length < size) {
    state.words = new Uint32Array(size * 2)
    state.floats = new Float32Array(state.words.buffer)
  }
  const { words, floats } = state
  const asset = (id: number, store: AssetStore<Uint32Array>) => {
    if (!id) return 0
    const known = resolved.get(id)
    if (known !== undefined) return known
    const ready = recordOf(id)?.kind === store.kind ? store.resolve(id) : undefined
    resolved.set(id, ready?.id ?? 0)
    if (!ready) return 0
    resolved.set(ready.id, ready.id)
    if (activeAssets.get(ready.id) !== ready.record.version) {
      native(4, ready.id, ready.value)
      activeAssets.set(ready.id, ready.record.version)
    }
    return ready.id
  }

  const player = world.columns(Player, 'read')
  const blend = world.columns(Blend, 'read')
  let offset = 2
  for (const slot of players) {
    if (world.dying[slot]) continue
    const id = world.idOf(slot)
    const hasBlend = world.has(id, Blend)
    controllers.set(id, entities.length)
    entities.push(id)
    words[offset] = asset(player.clip[slot], clips)
    words[offset + 1] = hasBlend ? asset(blend.to[slot], clips) : 0
    floats[offset + 2] = player.time[slot]
    floats[offset + 3] = player.speed[slot]
    floats[offset + 4] = player.weight[slot]
    words[offset + 5] = player.playing[slot] | (player.loop[slot] << 1)
    floats[offset + 6] = hasBlend ? blend.duration[slot] : 0
    floats[offset + 7] = hasBlend ? blend.elapsed[slot] : 0
    offset += playerSize
  }
  words[0] = entities.length
  words[1] = 0
  const skin = world.columns(Skin, 'read')
  for (const slot of skins) {
    if (world.dying[slot]) continue
    const skeleton = asset(skin.skeleton[slot], skeletons)
    if (!skeleton) continue
    const entity = world.idOf(slot)
    let owner = entity
    while (owner && !controllers.has(owner)) owner = world.parent(owner)
    words[offset] = entity
    words[offset + 1] = skeleton
    words[offset + 2] = controllers.get(owner) ?? noPlayer
    offset += skinSize
    words[1]++
  }
  for (const id of activeAssets.keys()) {
    if (resolved.get(id) === id) continue
    native(4, id, emptyAsset)
    activeAssets.delete(id)
  }

  const dt = world.paused ? 0 : Math.max(0, world.time - state.time)
  native(5, dt, words.subarray(0, offset))
  state.time = world.time
  offset = 2
  let active = false
  for (const id of entities) {
    const slot = id & entityMask
    const flags = words[offset + 5]
    active ||= (flags & 1) !== 0
    if (player.time[slot] !== floats[offset + 2] || world.has(id, Blend)) {
      const row = world.entity(id)
      const current = row.get(Player)
      current.time = floats[offset + 2]
      if (row.has(Blend)) {
        const fade = row.get(Blend)
        if (flags & 2) {
          current.clip = fade.to
          world.remove(id, Blend)
        } else {
          fade.elapsed = floats[offset + 7]
        }
      }
    }
    offset += playerSize
  }
  if (active && !world.paused && world.speed > 0) world.requestRender()
  if (!players.length && !skins.length) playback.delete(world)
}

import { AssetStore, onAssetEvict, recordOf, type AssetOptions } from './assets'
import { Bus, buses, gain, rate, Source, type AudioOutput } from './audio/contract'
import { createOutput } from './audio/output'
import { sceneHooks } from './scene/input'
import type { PlayOptions } from './audio/contract'
import type { World } from './world'

export { Bus, Listener, Source } from './audio/contract'
export type { BusName, PlayOptions } from './audio/contract'

type ClipSource = ArrayBuffer | string
const clips = /* @__PURE__ */ new AssetStore<ArrayBuffer>(
  'audio',
  (bytes) => bytes.byteLength,
)
const worlds = /* @__PURE__ */ new WeakMap<World, Playback>()
const sequence = /* @__PURE__ */ new WeakMap<World, number>()
let evictions = 0

type Playback = {
  output: AudioOutput
  prepared: Map<number, { resolved: number; version: number }>
  wanted: Set<number>
  bus?: typeof Bus.initial
  evictions: number
}

/** an encoded audio clip, from bytes, a URL, or a lazy asset loader */
export function clip(
  source: ClipSource | (() => Promise<ClipSource>),
  options?: AssetOptions,
): number {
  install()
  if (typeof source !== 'string' && typeof source !== 'function') {
    return clips.register(source, options)
  }
  return clips.register(async () => {
    const value = typeof source === 'function' ? await source() : source
    if (typeof value !== 'string') return value
    const response = await fetch(value)
    if (!response.ok) throw new Error(`audio clip returned HTTP ${response.status}`)
    return response.arrayBuffer()
  }, options)
}

/** queues a polyphonic one-shot, returning its request id within this world */
export function play(world: World, clip: number, options: PlayOptions = {}): number {
  if (recordOf(clip)?.kind !== 'audio') throw new RangeError(`invalid audio clip ${clip}`)
  if (options.at?.some((value) => !Number.isFinite(value))) {
    throw new RangeError('audio position must be finite')
  }
  install()
  const id = (sequence.get(world) ?? 0) + 1
  sequence.set(world, id)
  const state = playback(world)
  if (state?.output.acceptCue?.() === false) return id
  state?.output.pending.push({
    clip,
    position: options.at && [...options.at],
    volume: gain(options.volume ?? 1),
    pitch: rate(options.pitch ?? 1),
    bus: buses.indexOf(options.bus ?? 'sfx'),
  })
  world.requestRender()
  return id
}

function install() {
  if (sceneHooks.afterHierarchy === tick) return
  sceneHooks.afterHierarchy = tick
  sceneHooks.unmount = close
  onAssetEvict((record) => {
    if (record.kind === 'audio') evictions++
  })
}

function playback(world: World) {
  const existing = worlds.get(world)
  if (existing) return existing
  const output = createOutput(world)
  if (!output) return
  const state: Playback = {
    output,
    prepared: new Map(),
    wanted: new Set(),
    evictions,
  }
  worlds.set(world, state)
  return state
}

function close(world: World) {
  worlds.get(world)?.output.close()
  worlds.delete(world)
}

function tick(world: World) {
  const sources = world.dense(Source)
  const state = worlds.get(world) ?? (sources.length ? playback(world) : undefined)
  if (!state) return
  const { output, prepared, wanted } = state
  const cues = output.pending
  if (state.evictions !== evictions) {
    state.evictions = evictions
    for (const [id, loaded] of prepared) {
      if (recordOf(id) && recordOf(loaded.resolved)?.state === 'ready') continue
      output.setClip(id)
      prepared.delete(id)
    }
  }
  const bus = world.get(Bus)
  if (state.bus !== bus) {
    state.bus = bus
    output.setBus(
      Float32Array.from(buses, (name) =>
        name === 'master' ? gain(bus.master) : gain(bus.master) * gain(bus[name]),
      ),
    )
  }

  wanted.clear()
  const columns = world.columns(Source, 'read')
  for (const slot of sources) {
    if (columns.clip[slot] && !world.dying[slot]) wanted.add(columns.clip[slot])
  }
  for (const cue of cues) wanted.add(cue.clip)
  for (const id of wanted) {
    const resolved = recordOf(id)?.kind === 'audio' ? clips.resolve(id) : undefined
    const previous = prepared.get(id)
    if (resolved) {
      if (
        previous?.resolved === resolved.id &&
        previous.version === resolved.record.version
      )
        continue
      output.setClip(id, resolved.value)
      prepared.set(id, { resolved: resolved.id, version: resolved.record.version })
    } else if (previous) {
      output.setClip(id)
      prepared.delete(id)
    }
  }
  let pending = 0
  for (const cue of cues) {
    if (prepared.has(cue.clip)) output.play(cue)
    else {
      const state = recordOf(cue.clip)?.state
      if (state === 'loading' || state === 'evicted') cues[pending++] = cue
    }
  }
  cues.length = pending
  output.tick?.(sources)
}

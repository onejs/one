import { AppState } from '../../platform/appState'
import { quatRotateVec, type Vec3Tuple } from '../math'
import { GlobalTransform } from '../scene/components'
import { gain, Listener, rate, Source, type AudioOutput, type Cue } from './contract'
import type { World } from '../world'

type Point = [number, number, number]
type Voice = {
  input: AudioBufferSourceNode
  level: GainNode
  panner?: PannerNode
}
type SourceVoice = {
  clip: Clip
  loop: boolean
  spatial: boolean
  voice?: Voice
  seen: number
}
type Clip = { loading: Promise<AudioBuffer | undefined>; buffer?: AudioBuffer }

const origin: Vec3Tuple = [0, 0, 0]
const defaultForward: Vec3Tuple = [0, 0, 1]
const defaultUp: Vec3Tuple = [0, 1, 0]

function setParam(param: AudioParam, value: number) {
  const sample = Math.fround(value)
  if (param.value !== sample) param.value = sample
}

function setVector(x: AudioParam, y: AudioParam, z: AudioParam, point: Vec3Tuple) {
  setParam(x, point[0])
  setParam(y, point[1])
  setParam(z, point[2])
}

export function createOutput(world: World): AudioOutput | undefined {
  if (typeof AudioContext === 'undefined') return
  const context = new AudioContext()
  const clips = new Map<number, Clip>()
  const sources = new Map<number, SourceVoice>()
  const cues = new Map<Voice, Cue>()
  const gesture = new AbortController()
  const listenerPosition: Point = [0, 0, 0]
  const forward: Point = [0, 0, 1]
  const up: Point = [0, 1, 0]
  const position: Point = [0, 0, 0]
  let listenerGain = 1
  let bus: Float32Array = new Float32Array([1, 1, 1, 1, 1])
  let stamp = 0
  let pending: Cue[] = []
  let closed = false

  function resume() {
    if (context.state !== 'running' && AppState.current() !== 'background') {
      void context.resume().catch(() => {})
    }
  }
  function suspend() {
    // replacing the queue also invalidates cues still waiting for decode.
    pending = []
    void context.suspend().catch(() => {})
  }
  const unsubscribe = AppState.subscribe((state) => {
    if (state === 'background') suspend()
    else void context.resume().catch(() => {})
  })
  window.addEventListener('pointerup', resume, { signal: gesture.signal, capture: true })
  window.addEventListener('keydown', resume, { signal: gesture.signal, capture: true })
  if (AppState.current() === 'background') suspend()
  else if (navigator.userActivation?.isActive) resume()

  function stop(voice: Voice) {
    voice.input.onended = null
    voice.input.stop()
    voice.input.disconnect()
    voice.panner?.disconnect()
    voice.level.disconnect()
  }

  function start(
    buffer: AudioBuffer,
    loop: boolean,
    spatial: boolean,
    ended: () => void,
  ) {
    const input = context.createBufferSource()
    const level = context.createGain()
    input.buffer = buffer
    input.loop = loop
    let panner: PannerNode | undefined
    if (spatial) {
      panner = context.createPanner()
      panner.channelCount = 1
      panner.rolloffFactor = 0
      input.connect(panner).connect(level)
    } else input.connect(level)
    level.connect(context.destination)
    const voice = { input, level, panner }
    input.onended = () => {
      stop(voice)
      ended()
    }
    return voice
  }

  function configure(
    voice: Voice,
    position: Vec3Tuple,
    volume: number,
    pitch: number,
    group: number,
    reference = 1,
    maximum = 10000,
    rolloff = 1,
  ) {
    let level = gain(volume) * (bus[group] ?? bus[1]) * listenerGain
    if (voice.panner) {
      const { positionX, positionY, positionZ } = voice.panner
      setVector(positionX, positionY, positionZ, position)
      const distance = Math.hypot(
        position[0] - listenerPosition[0],
        position[1] - listenerPosition[1],
        position[2] - listenerPosition[2],
      )
      const ref = Math.max(0.001, Number.isFinite(reference) ? reference : 1)
      const max = Math.max(ref, Number.isFinite(maximum) ? maximum : 10000)
      const clamped = Math.min(max, Math.max(ref, distance))
      level *=
        ref /
        (ref + Math.max(0, Number.isFinite(rolloff) ? rolloff : 1) * (clamped - ref))
    }
    setParam(voice.level.gain, level)
    setParam(voice.input.playbackRate, rate(pitch))
  }

  function play(cue: Cue) {
    // the autoplay clock stays at zero until the first gesture. scheduling
    // missed cues there would play them all at once on unlock.
    if (context.state !== 'running' && !navigator.userActivation?.isActive) return
    const queue = pending
    void clips.get(cue.clip)?.loading.then((buffer) => {
      if (!buffer || closed || pending !== queue || AppState.current() === 'background')
        return
      const voice: Voice = start(buffer, false, !!cue.position, () => cues.delete(voice))
      cues.set(voice, cue)
      configure(voice, cue.position ?? origin, cue.volume, cue.pitch, cue.bus)
      voice.input.start()
    })
  }

  function tick(rows: readonly number[]) {
    const listener = context.listener
    const poses = world.columns(GlobalTransform, 'read')
    let listenerSlot = Infinity
    for (const slot of world.dense(Listener)) {
      if (!world.dying[slot] && slot < listenerSlot) listenerSlot = slot
    }
    const positionedListener =
      listenerSlot !== Infinity && world.has(world.idOf(listenerSlot), GlobalTransform)
    if (positionedListener) {
      const p = listenerSlot * 3
      const r = listenerSlot * 4
      const rot = poses.rotation
      listenerPosition[0] = poses.position[p]
      listenerPosition[1] = poses.position[p + 1]
      listenerPosition[2] = poses.position[p + 2]
      quatRotateVec(rot[r], rot[r + 1], rot[r + 2], rot[r + 3], 0, 0, 1, forward)
      quatRotateVec(rot[r], rot[r + 1], rot[r + 2], rot[r + 3], 0, 1, 0, up)
    } else listenerPosition.fill(0)
    listenerGain =
      listenerSlot === Infinity
        ? 1
        : gain(world.columns(Listener, 'read').gain[listenerSlot])
    setVector(
      listener.positionX,
      listener.positionY,
      listener.positionZ,
      listenerPosition,
    )
    setVector(
      listener.forwardX,
      listener.forwardY,
      listener.forwardZ,
      positionedListener ? forward : defaultForward,
    )
    setVector(
      listener.upX,
      listener.upY,
      listener.upZ,
      positionedListener ? up : defaultUp,
    )

    stamp++
    const columns = world.columns(Source, 'read')
    for (const slot of rows) {
      if (!columns.playing[slot] || world.dying[slot]) continue
      const clip = clips.get(columns.clip[slot])
      if (!clip?.buffer) continue
      const entity = world.idOf(slot)
      const loop = !!columns.loop[slot]
      const spatial = !!columns.spatial[slot]
      let entry = sources.get(entity)
      if (
        entry &&
        (entry.clip !== clip || entry.loop !== loop || entry.spatial !== spatial)
      ) {
        if (entry.voice) stop(entry.voice)
        entry = undefined
      }
      const isNew = !entry
      if (!entry) {
        const current: SourceVoice = { clip, loop, spatial, seen: stamp }
        current.voice = start(clip.buffer, loop, spatial, () => {
          current.voice = undefined
        })
        sources.set(entity, (entry = current))
      }
      entry.seen = stamp
      if (!entry.voice) continue
      const at = slot * 3
      const positioned = spatial && world.has(entity, GlobalTransform)
      if (positioned) {
        position[0] = poses.position[at]
        position[1] = poses.position[at + 1]
        position[2] = poses.position[at + 2]
      }
      configure(
        entry.voice,
        positioned ? position : origin,
        columns.volume[slot],
        columns.pitch[slot],
        columns.bus[slot],
        columns.refDistance[slot],
        columns.maxDistance[slot],
        columns.rolloff[slot],
      )
      if (isNew) entry.voice.input.start()
    }
    for (const [id, entry] of sources) {
      if (entry.seen === stamp) continue
      if (entry.voice) stop(entry.voice)
      sources.delete(id)
    }
    for (const [voice, cue] of cues) {
      configure(voice, cue.position ?? origin, cue.volume, cue.pitch, cue.bus)
    }
  }

  return {
    get pending() {
      return pending
    },
    setClip(id, bytes) {
      if (!bytes) return void clips.delete(id)
      const clip: Clip = {
        loading: context.decodeAudioData(bytes.slice(0)).then(
          (buffer) => {
            clip.buffer = buffer
            return buffer
          },
          () => undefined,
        ),
      }
      clips.set(id, clip)
      // the asset notification may precede decoding while an on-demand world is idle
      void clip.loading.then(() => {
        if (!closed) world.requestRender()
      })
    },
    setBus(gains) {
      bus = gains
    },
    play,
    tick,
    acceptCue() {
      // a hidden tab may not flush its queue until it returns.
      if (AppState.current() === 'background') return false
      if (navigator.userActivation?.isActive) resume()
      return true
    },
    close() {
      closed = true
      unsubscribe()
      gesture.abort()
      for (const entry of sources.values()) if (entry.voice) stop(entry.voice)
      for (const voice of cues.keys()) stop(voice)
      sources.clear()
      cues.clear()
      clips.clear()
      void context.close()
    },
  }
}

import { Audio, World } from 'one/game'
import * as C from './components'

// every sound is synthesized into a small mono wav the first time it plays, so the game ships no audio files

const rate = 22_050

function wav(seconds: number, sample: (t: number, i: number) => number) {
  const count = Math.round(seconds * rate)
  const bytes = new ArrayBuffer(44 + count * 2)
  const view = new DataView(bytes)
  const text = (at: number, value: string) => {
    for (let i = 0; i < value.length; i++) view.setUint8(at + i, value.charCodeAt(i))
  }
  text(0, 'RIFF')
  view.setUint32(4, 36 + count * 2, true)
  text(8, 'WAVEfmt ')
  view.setUint32(16, 16, true)
  view.setUint16(20, 1, true)
  view.setUint16(22, 1, true)
  view.setUint32(24, rate, true)
  view.setUint32(28, rate * 2, true)
  view.setUint16(32, 2, true)
  view.setUint16(34, 16, true)
  text(36, 'data')
  view.setUint32(40, count * 2, true)
  for (let i = 0; i < count; i++) {
    const value = Math.max(-1, Math.min(1, sample(i / rate, i)))
    view.setInt16(44 + i * 2, value * 32_767, true)
  }
  return bytes
}

/** deterministic white noise, so every build of a sound is the same */
function noise(seed: number) {
  let state = seed
  return () => {
    state = (state * 1_664_525 + 1_013_904_223) >>> 0
    return state / 2_147_483_648 - 1
  }
}

/** a one-pole low-pass over a source, `cutoff` in hertz */
function lowpass(source: () => number, cutoff: number) {
  const k = 1 - Math.exp((-2 * Math.PI * cutoff) / rate)
  let value = 0
  return (shift = cutoff) => {
    const step = shift === cutoff ? k : 1 - Math.exp((-2 * Math.PI * shift) / rate)
    value += (source() - value) * step
    return value
  }
}

const envelope = (t: number, attack: number, decay: number) =>
  Math.min(1, t / attack) * Math.exp(-t / decay)

// each damped sine obeys y[n] = 2r cos(w) y[n-1] - r² y[n-2]
function tones(
  seconds: number,
  attack: number,
  notes: [frequency: number, gain: number, decay: number, delay?: number][],
) {
  const mix = new Float64Array(Math.round(seconds * rate))
  for (const [frequency, gain, decay, delay = 0] of notes) {
    const step = (2 * Math.PI * frequency) / rate
    const r = Math.exp(-1 / (rate * decay))
    const a = 2 * r * Math.cos(step)
    const b = r * r
    const start = Math.ceil(delay * rate)
    const offset = start - delay * rate
    let previous = gain * Math.sin(step * (offset - 1)) * r ** (offset - 1)
    let value = gain * Math.sin(step * offset) * r ** offset
    for (let i = start; i < mix.length; i++) {
      mix[i] += value * Math.min(1, (i - start + offset) / (rate * attack))
      const next = a * value - b * previous
      previous = value
      value = next
    }
  }
  return wav(seconds, (_, i) => mix[i])
}

/** struck metal: inharmonic partials that ring and fade at their own rates */
function bell(fundamental: number, seconds: number, gain: number) {
  const partials = [
    [0.5, 0.5, 1.6],
    [1, 1, 1],
    [1.19, 0.6, 0.8],
    [1.56, 0.4, 0.6],
    [2, 0.35, 0.5],
    [2.51, 0.25, 0.35],
    [3.01, 0.15, 0.25],
  ]
  return tones(
    seconds,
    0.004,
    partials.map(([ratio, level, life]) => [
      fundamental * ratio,
      level * gain,
      (life * seconds) / 2.5,
    ]),
  )
}

const sounds = {
  /** the sea around the island; the swells divide the loop so it repeats without a seam */
  surf: () => {
    const seconds = 8
    const white = noise(11)
    const deep = lowpass(white, 260)
    const hiss = lowpass(white, 2_400)
    const body = new Float64Array(seconds * rate)
    for (let i = 0; i < body.length; i++) {
      const t = i / rate
      const swell = 0.55 + 0.45 * Math.sin((2 * Math.PI * t) / 4 - 1.2) ** 2
      const wash = Math.max(0, Math.sin((2 * Math.PI * t) / 8)) ** 3
      body[i] = deep() * 2.6 * swell + hiss() * 0.5 * wash
    }
    // fade the tail into the head, so the loop point is silent of clicks
    const blend = rate
    for (let i = 0; i < blend; i++) {
      const f = i / blend
      body[i] = body[i] * f + body[body.length - blend + i] * (1 - f)
    }
    return wav(seconds - 1, (_, i) => body[i] * 0.5)
  },
  toll: () => bell(98, 5, 0.26),
  ring: () => bell(523, 1.4, 0.13),
  dawn: () =>
    tones(3.2, 0.25, [
      [392, 0.12, 1.1],
      [494, 0.12, 1.1, 0.09],
      [587, 0.12, 1.1, 0.18],
      [784, 0.12, 1.1, 0.3],
    ]),
  thunk: () => {
    const white = noise(3)
    const dull = lowpass(white, 900)
    return wav(0.32, (t) => {
      const pitch = 70 + 90 * Math.exp(-t * 30)
      return (
        Math.sin(2 * Math.PI * pitch * t) * envelope(t, 0.002, 0.08) * 0.6 +
        dull() * envelope(t, 0.001, 0.02) * 0.9
      )
    })
  },
  chime: () =>
    wav(0.9, (t) => {
      const a = Math.sin(2 * Math.PI * 880 * t) * envelope(t, 0.003, 0.3)
      const b =
        t > 0.08
          ? Math.sin(2 * Math.PI * 1320 * (t - 0.08)) * envelope(t - 0.08, 0.003, 0.35)
          : 0
      return (a + b) * 0.22
    }),
  launch: () => {
    const white = noise(5)
    const air = lowpass(white, 1_800)
    return wav(0.4, (t) => {
      const sweep = 3_200 * Math.exp(-t * 7) + 300
      return air(sweep) * envelope(t, 0.01, 0.12) * 1.4
    })
  },
  blast: () => {
    const white = noise(7)
    const rumble = lowpass(white, 380)
    return wav(1, (t) => {
      const drop = 38 + 60 * Math.exp(-t * 14)
      return (
        rumble() * envelope(t, 0.003, 0.22) * 3.2 +
        Math.sin(2 * Math.PI * drop * t) * envelope(t, 0.002, 0.18) * 0.55
      )
    })
  },
  sizzle: () => {
    const white = noise(9)
    const smooth = lowpass(white, 5_000)
    return wav(0.3, (t) => {
      const crackle = white() > 0.96 ? 1 : 0.25
      return (white() - smooth()) * crackle * envelope(t, 0.005, 0.07) * 0.5
    })
  },
  falter: () => {
    const white = noise(13)
    const dull = lowpass(white, 220)
    return wav(0.7, (t) => {
      const flicker = 0.6 + 0.4 * Math.sign(Math.sin(2 * Math.PI * 17 * t))
      return (
        (dull() * 2.4 + Math.sin(2 * Math.PI * 55 * t) * 0.4) *
        envelope(t, 0.004, 0.18) *
        flicker
      )
    })
  },
  /** a deep horn from under the sea, for the leviathan */
  horn: () =>
    wav(4, (t) => {
      const swell = Math.min(1, t / 0.9) * Math.exp(-Math.max(0, t - 1.6) * 1.6)
      const wobble = 1 + 0.012 * Math.sin(2 * Math.PI * 4.5 * t)
      let sum = 0
      for (let h = 1; h <= 6; h++)
        sum += (Math.sin(2 * Math.PI * 49 * h * wobble * t) / h) * (h === 1 ? 1 : 0.55)
      return sum * swell * 0.22
    }),
  deny: () =>
    wav(0.24, (t) => {
      const tone = t < 0.1 ? 220 : t > 0.12 ? 185 : 0
      return Math.sin(2 * Math.PI * tone * t) * (t < 0.1 ? 1 : 0.8) * 0.12
    }),
}

const clips = Object.fromEntries(
  Object.entries(sounds).map(([name, make]) => [name, Audio.clip(async () => make())]),
) as Record<keyof typeof sounds, number>

/** plays the island: the sea all the time, and a cue for each thing that happens */
export function installSound(world: ReturnType<typeof World.create>, showcase: boolean) {
  world.spawn(
    Audio.Source({
      clip: clips.surf,
      loop: true,
      spatial: false,
      bus: 'ambient',
      volume: 0.7,
    }),
  )
  if (showcase) return
  const last = new Map<number, number>()
  // crowds of creatures fall at once; one cue per short window keeps it a sound, not a roar
  const cue = (clip: number, volume: number, spacing = 0.05) => {
    const now = world.time
    if (now - (last.get(clip) ?? -1) < spacing) return
    last.set(clip, now)
    // pitch varies outside the world's seeded random, so sound never changes a game
    Audio.play(world, clip, { volume, pitch: 0.94 + Math.random() * 0.12 })
  }
  world.listen(C.WaveStarted, () => cue(clips.toll, 1, 0))
  world.listen(C.Cleared, () => cue(clips.dawn, 1, 0))
  world.listen(C.Built, () => cue(clips.thunk, 0.9))
  world.listen(C.Upgraded, () => cue(clips.chime, 0.9))
  world.listen(C.Rejected, () => cue(clips.deny, 0.8, 0.2))
  world.listen(C.Fired, () => cue(clips.launch, 0.5, 0.08))
  world.listen(C.Exploded, () => cue(clips.blast, 0.7, 0.1))
  world.listen(C.Pulsed, () => cue(clips.ring, 0.7, 0.1))
  world.listen(C.Killed, ({ burned }) => burned && cue(clips.sizzle, 0.6, 0.07))
  world.listen(C.Leaked, () => cue(clips.falter, 0.8, 0.25))
  world.listen(C.Risen, () => cue(clips.horn, 1, 0))
}

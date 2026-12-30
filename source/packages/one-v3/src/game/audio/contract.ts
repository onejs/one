import { f32 } from 'typegpu/data'
import { assetField, boolField, enumField, renderComponent, resource } from '../world'
import type { Vec3Tuple } from '../math'

export const buses = ['master', 'sfx', 'music', 'ambient', 'ui'] as const
export type BusName = (typeof buses)[number]
type BusGains = Record<BusName, number>

export const Bus = /* @__PURE__ */ resource<BusGains>(
  'js',
  /* @__PURE__ */ Object.freeze({ master: 1, sfx: 1, music: 1, ambient: 1, ui: 1 }),
)

export const Listener = /* @__PURE__ */ renderComponent(
  { gain: f32 },
  { gain: 1 },
  'Audio.Listener',
)

export const Source = /* @__PURE__ */ renderComponent(
  {
    clip: assetField,
    volume: f32,
    pitch: f32,
    loop: boolField,
    playing: boolField,
    spatial: boolField,
    refDistance: f32,
    maxDistance: f32,
    rolloff: f32,
    bus: /* @__PURE__ */ enumField(...buses),
  },
  {
    volume: 1,
    pitch: 1,
    playing: true,
    spatial: true,
    refDistance: 1,
    maxDistance: 10000,
    rolloff: 1,
    bus: 'sfx',
  },
  'Audio.Source',
)

export type PlayOptions = {
  at?: Vec3Tuple
  volume?: number
  pitch?: number
  bus?: BusName
}

export type Cue = {
  clip: number
  position?: Vec3Tuple
  volume: number
  pitch: number
  bus: number
}

export type AudioOutput = {
  readonly pending: Cue[]
  setClip(id: number, bytes?: ArrayBuffer): void
  setBus(gains: Float32Array): void
  play(cue: Cue): void
  close(): void
  tick?(sources: readonly number[]): void
  acceptCue?(): boolean
}

export function gain(value: number) {
  return Number.isFinite(value) ? Math.min(1, Math.max(0, value)) : 1
}

export function rate(value: number) {
  return Number.isFinite(value) ? Math.min(4, Math.max(0.25, value)) : 1
}

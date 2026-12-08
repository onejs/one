import type { AudioEqualizer } from './types'

export const audioEqualizerFrequencies: readonly number[] = Object.freeze([
  60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000,
])

export function readEqualizer(settings: AudioEqualizer) {
  if (!settings || typeof settings !== 'object') {
    throw new Error('AudioPlayer.setEqualizer: expected equalizer settings')
  }
  const { enabled, preamp, gains } = settings
  if (typeof enabled !== 'boolean') {
    throw new Error('AudioPlayer.setEqualizer: expected enabled to be a boolean')
  }
  const validGain = (value: unknown) =>
    typeof value === 'number' && Number.isFinite(value) && value >= -12 && value <= 12
  const bands =
    Array.isArray(gains) && gains.length === audioEqualizerFrequencies.length
      ? Array.from<number>(gains)
      : []
  if (!validGain(preamp) || !bands.length || !bands.every(validGain)) {
    throw new Error(
      'AudioPlayer.setEqualizer: expected a preamp and ten gains from -12 to 12 dB',
    )
  }
  return { enabled, preamp, gains: bands }
}

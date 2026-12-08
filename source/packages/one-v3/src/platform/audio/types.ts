import type {
  AudioNowPlayingInfo,
  AudioSample,
  PitchCorrectionQuality,
} from './contracts'

// player instance shapes behind One.Audio, mirroring expo-audio. AudioPlayer
// is the shared interface both platform classes implement; AudioStatus is
// expo's status object minus live-stream and player-internals reporting.

export type AudioSourceObject = {
  uri?: string
  headers?: Record<string, string>
  name?: string
}

export type AudioSource = string | number | AudioSourceObject | null

export type AudioPlayerOptions = {
  updateInterval?: number
  crossOrigin?: 'anonymous' | 'use-credentials'
}

export type AudioEqualizer = {
  enabled: boolean
  /** Preamp gain in dB, from -12 to 12. */
  preamp: number
  /** Ten gains in dB, from -12 to 12, in audioEqualizerFrequencies order. */
  gains: readonly number[]
}

export type AudioStatus = {
  currentTime: number
  didJustFinish: boolean
  duration: number
  error: string | null
  id: string
  isBuffering: boolean
  isLoaded: boolean
  loop: boolean
  mute: boolean
  playbackRate: number
  playing: boolean
  shouldCorrectPitch?: boolean
}

export type AudioPlayerSubscription = {
  remove: () => void
}

export type { AudioSample, AudioSampleChannel } from './contracts'
export type AudioEvents = {
  playbackStatusUpdate(status: AudioStatus): void
  audioSampleUpdate(sample: AudioSample): void
}

export type AudioListenerArgs = {
  [Event in keyof AudioEvents]: [event: Event, listener: AudioEvents[Event]]
}[keyof AudioEvents]

export interface AudioPlayer {
  readonly id: string
  readonly currentTime: number
  readonly duration: number
  readonly playing: boolean
  readonly paused: boolean
  readonly isLoaded: boolean
  readonly isBuffering: boolean
  readonly isAudioSamplingSupported: boolean
  loop: boolean
  muted: boolean
  volume: number
  // -1 is all left, 1 all right
  pan: number
  readonly playbackRate: number
  shouldCorrectPitch: boolean
  play: () => void
  pause: () => void
  seekTo: (
    seconds: number,
    toleranceMillisBefore?: number,
    toleranceMillisAfter?: number,
  ) => Promise<void>
  replace: (source: AudioSource) => void
  // take the one now playing session with this metadata, moving it from the
  // singleton or another player without clearing the system controls.
  setNowPlayingInfo: (info: AudioNowPlayingInfo) => Promise<void>
  // release the session when this player owns it; otherwise a no-op.
  clearNowPlayingInfo: () => Promise<void>
  remove: () => void
  getStatus: () => AudioStatus
  setPlaybackRate: (rate: number, pitchCorrectionQuality?: PitchCorrectionQuality) => void
  setEqualizer: (settings: AudioEqualizer) => void
  setAudioSamplingEnabled: (enabled: boolean) => void
  addListener<Event extends keyof AudioEvents>(
    event: Event,
    listener: AudioEvents[Event],
  ): AudioPlayerSubscription
  removeAllListeners: () => void
}

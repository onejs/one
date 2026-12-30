export type AudioRecordingPermission = 'undetermined' | 'granted' | 'denied'
export type AudioPlaybackState =
  | 'idle'
  | 'loading'
  | 'playing'
  | 'paused'
  | 'ended'
  | 'failed'
export type AudioRecordingState = 'idle' | 'recording' | 'paused'

export interface AudioPlaybackStatus {
  state: AudioPlaybackState
  uri?: string
  positionMs: number
  durationMs?: number
  error?: string
}

// with either field set, play prepares the item and seeks before any sound,
// resolving once it is ready at the position.
export interface AudioPlayOptions {
  // keep paused first to avoid a Swift C++ interop padding mismatch on iOS.
  paused?: boolean
  positionMs?: number
}

export interface AudioRecordingStatus {
  state: AudioRecordingState
  uri?: string
  durationMs: number
}

export interface AudioRecordingResult {
  uri: string
  durationMs: number
  size: number
}

export type MicrophoneEndReason = 'stopped' | 'interrupted' | 'failed'

export interface MicrophoneChunk {
  // one channel, from -1 to 1
  samples: Float32Array<ArrayBuffer>
  // what the device really used, often 48000
  sampleRate: number
  // samples lost since the last chunk, because the app fell two seconds behind
  dropped: number
}

export interface MicrophoneOptions {
  onSamples: (chunk: MicrophoneChunk) => void
  onEnd?: (reason: MicrophoneEndReason) => void
}

export interface Microphone {
  stop(): void
}

export type AudioInterruptionType = 'began' | 'ended'

export interface AudioInterruptionEvent {
  type: AudioInterruptionType
  shouldResume: boolean
}

export interface AudioNowPlayingInfo {
  title: string
  artist?: string
  albumTitle?: string
  artworkUri?: string
}

export type PitchCorrectionQuality = 'low' | 'medium' | 'high'

export interface AudioPlayerStatus {
  currentTime: number
  duration: number
  playing: boolean
  paused: boolean
  isLoaded: boolean
  isBuffering: boolean
  loop: boolean
  muted: boolean
  volume: number
  playbackRate: number
  shouldCorrectPitch: boolean
  error?: string
  didJustFinish: boolean
}

export interface AudioSampleChannel {
  frames: number[]
}

export interface AudioSample {
  channels: AudioSampleChannel[]
  timestamp: number
}

export type AudioRemoteCommandType = 'play' | 'pause' | 'seek'

export interface AudioRemoteCommandEvent {
  type: AudioRemoteCommandType
  positionMs?: number
  playerId?: string
}

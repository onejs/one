import type {
  AudioRecordingPermission,
  AudioPlaybackStatus,
  AudioPlayOptions,
  AudioRecordingStatus,
  AudioRecordingResult,
  AudioInterruptionEvent,
  AudioNowPlayingInfo,
  PitchCorrectionQuality,
  AudioPlayerStatus,
  AudioSample,
  AudioRemoteCommandEvent,
  MicrophoneEndReason,
} from '../audio/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

// what the microphone heard since the last read: 32-bit float samples
export interface MicrophoneRead {
  samples: ArrayBuffer
  sampleRate: number
  dropped: number
}

export interface OneAudio extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getRecordingPermissionStatus(): Promise<AudioRecordingPermission>
  requestRecordingPermission(): Promise<AudioRecordingPermission>
  play(uri: string, options: AudioPlayOptions): Promise<AudioPlaybackStatus>
  getPlaybackStatus(): Promise<AudioPlaybackStatus>
  pause(): Promise<AudioPlaybackStatus>
  resume(): Promise<AudioPlaybackStatus>
  seek(positionMs: number): Promise<AudioPlaybackStatus>
  stop(): Promise<void>
  startRecording(): Promise<AudioRecordingStatus>
  getRecordingStatus(): Promise<AudioRecordingStatus>
  pauseRecording(): Promise<AudioRecordingStatus>
  resumeRecording(): Promise<AudioRecordingStatus>
  stopRecording(): Promise<AudioRecordingResult>
  // onReady means there is something to read, once until it is read. after
  // onEnd or stopMicrophone the last samples can still be read.
  startMicrophone(
    onReady: () => void,
    onEnd: (reason: MicrophoneEndReason) => void,
  ): Promise<void>
  readMicrophone(): MicrophoneRead
  stopMicrophone(): Promise<void>
  addInterruptionListener(onEvent: (event: AudioInterruptionEvent) => void): () => void
  setNowPlayingInfo(info: AudioNowPlayingInfo): Promise<void>
  clearNowPlayingInfo(): Promise<void>
  addRemoteCommandListener(onEvent: (event: AudioRemoteCommandEvent) => void): () => void
  createPlayer(sourceUri?: string, headers?: Record<string, string>): string
  playerPlay(playerId: string): void
  playerPause(playerId: string): void
  playerSeek(
    playerId: string,
    seconds: number,
    toleranceBeforeMs?: number,
    toleranceAfterMs?: number,
  ): Promise<void>
  playerReplace(
    playerId: string,
    sourceUri?: string,
    headers?: Record<string, string>,
  ): void
  removePlayer(playerId: string): void
  setPlayerNowPlayingInfo(playerId: string, info: AudioNowPlayingInfo): Promise<void>
  clearPlayerNowPlayingInfo(playerId: string): Promise<void>
  getPlayerStatus(playerId: string): AudioPlayerStatus
  setPlayerRate(
    playerId: string,
    rate: number,
    pitchQuality?: PitchCorrectionQuality,
  ): void
  setPlayerVolume(playerId: string, volume: number): void
  setPlayerPan(playerId: string, pan: number): void
  setPlayerEqualizer(
    playerId: string,
    enabled: boolean,
    preamp: number,
    gains: number[],
  ): void
  setPlayerMuted(playerId: string, muted: boolean): void
  setPlayerLoop(playerId: string, loop: boolean): void
  setPlayerPitchCorrection(playerId: string, enabled: boolean): void
  supportsPlayerSampling(playerId: string): boolean
  setPlayerSamplingEnabled(playerId: string, enabled: boolean): void
  readPlayerAudioSample(playerId: string): AudioSample | undefined
}

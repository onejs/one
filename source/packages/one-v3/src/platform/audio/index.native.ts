import { AudioBusyError, AudioPermissionError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import { validateCallback } from '../validateCallback'
import { audioNative as native, withAudioNative } from './hybrid'
import { openMicrophone } from './microphone'
import { AudioPlayer, createPlayer } from './player.native'
import { nativeAudioUri } from './source'
import type {
  AudioPlaybackStatus,
  AudioPlayOptions,
  AudioRecordingPermission,
  AudioRecordingResult,
  AudioRecordingStatus,
  AudioInterruptionEvent,
  AudioNowPlayingInfo,
  AudioRemoteCommandEvent,
  Microphone,
  MicrophoneOptions,
} from './contracts'

export type {
  AudioPlaybackState,
  AudioPlaybackStatus,
  AudioPlayOptions,
  AudioRecordingPermission,
  AudioRecordingResult,
  AudioRecordingState,
  AudioRecordingStatus,
  AudioInterruptionEvent,
  AudioInterruptionType,
  AudioNowPlayingInfo,
  AudioRemoteCommandEvent,
  AudioRemoteCommandType,
  Microphone,
  MicrophoneChunk,
  MicrophoneEndReason,
  MicrophoneOptions,
  PitchCorrectionQuality,
} from './contracts'
export type * from './types'

export const Audio = Object.freeze({
  PermissionError: AudioPermissionError,
  BusyError: AudioBusyError,
  getRecordingPermissionStatus: (): Promise<AudioRecordingPermission> =>
    withAudioNative((driver) => driver.getRecordingPermissionStatus()).catch(
      rethrowNativeError,
    ),
  requestRecordingPermission: (): Promise<AudioRecordingPermission> =>
    withAudioNative((driver) => driver.requestRecordingPermission()).catch(
      rethrowNativeError,
    ),
  play: (uri: string, options?: AudioPlayOptions): Promise<AudioPlaybackStatus> => {
    const resolvedUri = nativeAudioUri(uri)
    return withAudioNative((driver) => driver.play(resolvedUri, options ?? {})).catch(
      rethrowNativeError,
    )
  },
  getPlaybackStatus: (): Promise<AudioPlaybackStatus> =>
    withAudioNative((driver) => driver.getPlaybackStatus()).catch(rethrowNativeError),
  pause: (): Promise<AudioPlaybackStatus> =>
    withAudioNative((driver) => driver.pause()).catch(rethrowNativeError),
  resume: (): Promise<AudioPlaybackStatus> =>
    withAudioNative((driver) => driver.resume()).catch(rethrowNativeError),
  seek: (positionMs: number): Promise<AudioPlaybackStatus> =>
    withAudioNative((driver) => driver.seek(positionMs)).catch(rethrowNativeError),
  stop: (): Promise<void> =>
    withAudioNative((driver) => driver.stop()).catch(rethrowNativeError),
  startRecording: (): Promise<AudioRecordingStatus> =>
    withAudioNative((driver) => driver.startRecording()).catch(rethrowNativeError),
  getRecordingStatus: (): Promise<AudioRecordingStatus> =>
    withAudioNative((driver) => driver.getRecordingStatus()).catch(rethrowNativeError),
  pauseRecording: (): Promise<AudioRecordingStatus> =>
    withAudioNative((driver) => driver.pauseRecording()).catch(rethrowNativeError),
  resumeRecording: (): Promise<AudioRecordingStatus> =>
    withAudioNative((driver) => driver.resumeRecording()).catch(rethrowNativeError),
  stopRecording: (): Promise<AudioRecordingResult> =>
    withAudioNative((driver) => driver.stopRecording()).catch(rethrowNativeError),
  startMicrophone: (options: MicrophoneOptions): Promise<Microphone> =>
    openMicrophone(
      {
        start: (onReady, onEnd) =>
          withAudioNative((driver) => driver.startMicrophone(onReady, onEnd)),
        read: () => {
          const { samples, sampleRate, dropped } = native().readMicrophone()
          return { samples: new Float32Array(samples), sampleRate, dropped }
        },
        stop: () => native().stopMicrophone(),
      },
      options,
    ).catch(rethrowNativeError),
  watchInterruptions: (
    onEvent: (event: AudioInterruptionEvent) => void,
  ): (() => void) => {
    validateCallback(onEvent, 'Audio.watchInterruptions: onEvent must be a function')
    return native().addInterruptionListener(onEvent)
  },
  setNowPlayingInfo: (info: AudioNowPlayingInfo): Promise<void> =>
    withAudioNative((driver) => driver.setNowPlayingInfo(info)).catch(rethrowNativeError),
  clearNowPlayingInfo: (): Promise<void> =>
    withAudioNative((driver) => driver.clearNowPlayingInfo()).catch(rethrowNativeError),
  watchRemoteCommands: (
    onEvent: (event: AudioRemoteCommandEvent) => void,
  ): (() => void) => {
    validateCallback(onEvent, 'Audio.watchRemoteCommands: onEvent must be a function')
    return native().addRemoteCommandListener(onEvent)
  },
  AudioPlayer,
  createPlayer,
})

import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { base64ToBytes } from '../crypto/bytes'
import { listenToDeviceService } from '../deviceService'
import type { OneAudio } from '../specs/OneAudio.nitro'
import type {
  AudioInterruptionEvent,
  AudioRemoteCommandEvent,
  MicrophoneEndReason,
} from './contracts'

// player calls are synchronous on the main thread the app runs on
function sync<T>(method: string, args: object): T {
  return callAndroidServiceSync('Audio', method, args)
}

const call = <Result>(method: string, options?: object) =>
  callAndroidService<Result>('Audio', method, options)

const isInterruption = (value: unknown): value is AudioInterruptionEvent =>
  typeof value === 'object' &&
  value !== null &&
  'type' in value &&
  (value.type === 'began' || value.type === 'ended') &&
  'shouldResume' in value &&
  typeof value.shouldResume === 'boolean'

const isRemoteCommand = (value: unknown): value is AudioRemoteCommandEvent =>
  typeof value === 'object' &&
  value !== null &&
  'type' in value &&
  (value.type === 'play' || value.type === 'pause' || value.type === 'seek')

const isMicrophoneEvent = (value: unknown): value is 'ready' | MicrophoneEndReason =>
  value === 'ready' || value === 'interrupted' || value === 'failed'

let stopListening: (() => void) | undefined

type AudioDriver = Omit<OneAudio, '__type' | 'name' | 'toString' | 'equals' | 'dispose'>

const driver: AudioDriver = {
  getRecordingPermissionStatus: () => call('getRecordingPermissionStatus'),
  requestRecordingPermission: () => call('requestRecordingPermission'),
  play: (uri, options) => call('play', { uri, ...options }),
  getPlaybackStatus: () => call('getPlaybackStatus'),
  pause: () => call('pause'),
  resume: () => call('resume'),
  seek: (positionMs) => call('seek', { positionMs }),
  stop: () => call('stop'),
  startRecording: () => call('startRecording'),
  getRecordingStatus: () => call('getRecordingStatus'),
  pauseRecording: () => call('pauseRecording'),
  resumeRecording: () => call('resumeRecording'),
  stopRecording: () => call('stopRecording'),
  startMicrophone: async (onReady, onEnd) => {
    await call('startMicrophone')
    stopListening = listenToDeviceService(
      'audio/microphone',
      isMicrophoneEvent,
      (event) => (event === 'ready' ? onReady() : onEnd(event)),
    )
    // the first samples can be ready before anyone listens
    onReady()
  },
  readMicrophone: () => {
    const { samples, sampleRate, dropped } = sync<{
      samples: string
      sampleRate: number
      dropped: number
    }>('readMicrophone', {})
    const heard = new Int16Array(base64ToBytes(samples, 'Audio.startMicrophone').buffer)
    const values = new Float32Array(heard.length)
    for (let index = 0; index < heard.length; index++)
      values[index] = heard[index] / 32768
    return { samples: values.buffer, sampleRate, dropped }
  },
  stopMicrophone: () => {
    stopListening?.()
    return call('stopMicrophone')
  },
  addInterruptionListener: (onEvent) =>
    listenToDeviceService('audio/interruption', isInterruption, onEvent),
  setNowPlayingInfo: (info) => call('setNowPlayingInfo', { info }),
  clearNowPlayingInfo: () => call('clearNowPlayingInfo'),
  addRemoteCommandListener: (onEvent) =>
    listenToDeviceService('audio/remoteCommand', isRemoteCommand, onEvent),
  createPlayer: (uri, headers) => sync('createPlayer', { uri, headers }),
  playerPlay: (playerId) => sync('playerPlay', { playerId }),
  playerPause: (playerId) => sync('playerPause', { playerId }),
  playerSeek: (playerId, seconds) => call('playerSeek', { playerId, seconds }),
  playerReplace: (playerId, uri, headers) =>
    sync('playerReplace', { playerId, uri, headers }),
  removePlayer: (playerId) => sync('removePlayer', { playerId }),
  setPlayerNowPlayingInfo: (playerId, info) =>
    call('setPlayerNowPlayingInfo', { playerId, info }),
  clearPlayerNowPlayingInfo: (playerId) =>
    call('clearPlayerNowPlayingInfo', { playerId }),
  getPlayerStatus: (playerId) => sync('getPlayerStatus', { playerId }),
  setPlayerRate: (playerId, rate, pitchQuality) =>
    sync('setPlayerRate', { playerId, rate, pitchQuality }),
  setPlayerVolume: (playerId, volume) => sync('setPlayerVolume', { playerId, volume }),
  setPlayerPan: (playerId, pan) => sync('setPlayerPan', { playerId, pan }),
  setPlayerEqualizer: (playerId, enabled, preamp, gains) =>
    sync('setPlayerEqualizer', { playerId, enabled, preamp, gains }),
  setPlayerMuted: (playerId, muted) => sync('setPlayerMuted', { playerId, muted }),
  setPlayerLoop: (playerId, loop) => sync('setPlayerLoop', { playerId, loop }),
  setPlayerPitchCorrection: (playerId, enabled) =>
    sync('setPlayerPitchCorrection', { playerId, enabled }),
  supportsPlayerSampling: () => false,
  setPlayerSamplingEnabled: () => {},
  readPlayerAudioSample: () => undefined,
}

export function audioNative(): AudioDriver {
  return driver
}

export function withAudioNative<T>(run: (driver: AudioDriver) => Promise<T>): Promise<T> {
  return run(driver)
}

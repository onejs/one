import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import type { OneAudio } from '../specs/OneAudio.nitro'
import type { AudioInterruptionEvent, AudioRemoteCommandEvent } from './contracts'

type Reply<T> = { value: T } | { error: string }

declare global {
  function __peachCall<T>(op: 'androidAudio', method: string, args: string): Reply<T>
}

// player calls are synchronous on the main thread the app runs on
function sync<T>(method: string, args: object): T {
  const reply = __peachCall<T>('androidAudio', method, JSON.stringify(args))
  if ('error' in reply) throw new Error(reply.error)
  return reply.value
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

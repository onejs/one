import type { OneAudio } from '../specs/OneAudio.nitro'
import type { AudioPlayerStatus } from './contracts'
import type { PlayerDriver } from './playerDriver'
import type { AudioSample } from './types'

declare global {
  function __peachCall(op: 'linuxAudio', action: 'create'): string
  function __peachCall(op: 'linuxAudio', action: 'status', id: string): AudioPlayerStatus
  function __peachCall(
    op: 'linuxAudio',
    action: 'samples',
    id: string,
  ): AudioSample | undefined
  function __peachCall(
    op: 'linuxAudio',
    action: 'equalizer',
    id: string,
    enabled: number,
    preamp: number,
    gains: Float64Array<ArrayBuffer>,
  ): void
  function __peachCall(
    op: 'linuxAudio',
    action:
      | 'source'
      | 'play'
      | 'pause'
      | 'seek'
      | 'volume'
      | 'pan'
      | 'mute'
      | 'loop'
      | 'sampling'
      | 'remove',
    id: string,
    value?: string | number,
  ): void
}

function replace(id: string, uri?: string, headers?: Record<string, string>) {
  if (headers && Object.keys(headers).length)
    throw new Error('Audio: custom request headers are unavailable on Linux')
  __peachCall('linuxAudio', 'source', id, uri)
}

const driver: PlayerDriver &
  Pick<OneAudio, 'setPlayerSamplingEnabled' | 'readPlayerAudioSample'> = {
  createPlayer(uri, headers) {
    const id = __peachCall('linuxAudio', 'create')
    try {
      if (uri !== undefined) replace(id, uri, headers)
      return id
    } catch (error) {
      __peachCall('linuxAudio', 'remove', id)
      throw error
    }
  },
  playerReplace: replace,
  playerPlay: (id) => __peachCall('linuxAudio', 'play', id),
  playerPause: (id) => __peachCall('linuxAudio', 'pause', id),
  playerSeek: async (id, seconds) => __peachCall('linuxAudio', 'seek', id, seconds),
  getPlayerStatus: (id) => __peachCall('linuxAudio', 'status', id),
  setPlayerVolume: (id, volume) => __peachCall('linuxAudio', 'volume', id, volume),
  setPlayerPan: (id, pan) => __peachCall('linuxAudio', 'pan', id, pan),
  setPlayerEqualizer: (id, enabled, preamp, gains) =>
    __peachCall(
      'linuxAudio',
      'equalizer',
      id,
      Number(enabled),
      preamp,
      new Float64Array(gains),
    ),
  setPlayerMuted: (id, muted) => __peachCall('linuxAudio', 'mute', id, Number(muted)),
  setPlayerLoop: (id, loop) => __peachCall('linuxAudio', 'loop', id, Number(loop)),
  setPlayerSamplingEnabled: (id, enabled) =>
    __peachCall('linuxAudio', 'sampling', id, Number(enabled)),
  readPlayerAudioSample: (id) => __peachCall('linuxAudio', 'samples', id),
  removePlayer: (id) => __peachCall('linuxAudio', 'remove', id),
  setPlayerRate(_id, rate) {
    if (rate !== 1) throw new Error('Audio: playback rate is unavailable on Linux')
  },
  setPlayerPitchCorrection(_id, enabled) {
    if (enabled) throw new Error('Audio: pitch correction is unavailable on Linux')
  },
  setPlayerNowPlayingInfo: async () => {
    throw new Error('Audio: system media controls are unavailable on Linux')
  },
  clearPlayerNowPlayingInfo: async () => {},
}

export function audioNative(): PlayerDriver {
  return driver
}

import type { OneAudio } from '../specs/OneAudio.nitro'
import type { AudioPlayerOptions, AudioSample } from './types'

export type PlayerDriver = Pick<
  OneAudio,
  | 'playerPlay'
  | 'playerPause'
  | 'playerSeek'
  | 'playerReplace'
  | 'removePlayer'
  | 'setPlayerNowPlayingInfo'
  | 'clearPlayerNowPlayingInfo'
  | 'getPlayerStatus'
  | 'setPlayerRate'
  | 'setPlayerVolume'
  | 'setPlayerPan'
  | 'setPlayerEqualizer'
  | 'setPlayerMuted'
  | 'setPlayerLoop'
  | 'setPlayerPitchCorrection'
> & {
  createPlayer: (
    uri?: string,
    headers?: Record<string, string>,
    options?: AudioPlayerOptions,
  ) => string
  supportsPlayerSampling?: (id: string) => boolean
  listenToPlayerSamples?: (
    id: string,
    listener: (sample: AudioSample) => void,
  ) => () => void
}

export let stagePlayerDriver: PlayerDriver | undefined

export function installStagePlayerDriver(driver: PlayerDriver): void {
  stagePlayerDriver = driver
}

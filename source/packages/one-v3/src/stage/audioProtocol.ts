import type { AudioPlayerStatus } from '../platform/audio/contracts'
import type { PlayerDriver } from '../platform/audio/playerDriver'
import type { AudioPlayerOptions, AudioSample } from '../platform/audio/types'

type PlayerCommands = Omit<
  PlayerDriver,
  'createPlayer' | 'getPlayerStatus' | 'supportsPlayerSampling' | 'listenToPlayerSamples'
> & {
  setAudioSamplingEnabled: (playerId: string, enabled: boolean) => void
}

type ArgumentsAfterPlayer<Args extends unknown[]> = Args extends [string, ...infer Rest]
  ? Rest
  : never

export type StageAudioCommand = {
  [Method in keyof PlayerCommands]: {
    method: Method
    args: ArgumentsAfterPlayer<Parameters<PlayerCommands[Method]>>
  } & (ReturnType<PlayerCommands[Method]> extends Promise<void>
    ? { request: number }
    : {})
}[keyof PlayerCommands]

export type StageAudioRequest = { type: 'audio'; id: string } & (
  | { method: 'createPlayer'; uri: string | undefined; options: AudioPlayerOptions }
  | StageAudioCommand
)

export type StageAudioEvent = { type: 'audio'; id: string } & (
  | { event: 'status'; status: AudioPlayerStatus; supportsSampling: boolean }
  | { event: 'sample'; sample: AudioSample }
  | { event: 'result'; request: number; error?: string }
)

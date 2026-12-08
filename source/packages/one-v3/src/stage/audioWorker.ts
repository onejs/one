import { installStagePlayerDriver } from '../platform/audio/playerDriver'
import type { AudioPlayerStatus } from '../platform/audio/contracts'
import type { AudioSample } from '../platform/audio/types'
import type {
  StageAudioCommand,
  StageAudioEvent,
  StageAudioRequest,
} from './audioProtocol'

type AsyncCommand = Extract<StageAudioCommand, { request: number }>

export function connectStageAudio(
  send: (message: StageAudioRequest) => void,
  supportsSampling: boolean,
) {
  let nextPlayer = 0
  let nextRequest = 0
  const players = new Map<
    string,
    {
      status: AudioPlayerStatus
      supportsSampling: boolean
      sample?: (sample: AudioSample) => void
    }
  >()
  const pending = new Map<number, (error?: string) => void>()
  const command = (id: string, message: StageAudioCommand) =>
    send({ type: 'audio', id, ...message })
  const call = (
    id: string,
    message: {
      [Method in AsyncCommand['method']]: Omit<
        Extract<AsyncCommand, { method: Method }>,
        'request'
      >
    }[AsyncCommand['method']],
  ) =>
    new Promise<void>((resolve, reject) => {
      const request = ++nextRequest
      pending.set(request, (error) =>
        error === undefined ? resolve() : reject(new Error(error)),
      )
      command(id, { ...message, request })
    })

  installStagePlayerDriver({
    createPlayer(uri, _headers, options = {}) {
      const id = `stage-audio-${++nextPlayer}`
      players.set(id, {
        supportsSampling,
        status: {
          currentTime: 0,
          duration: 0,
          playing: false,
          paused: false,
          isLoaded: false,
          isBuffering: false,
          loop: false,
          muted: false,
          volume: 1,
          playbackRate: 1,
          shouldCorrectPitch: true,
          didJustFinish: false,
        },
      })
      send({ type: 'audio', id, method: 'createPlayer', uri, options })
      return id
    },
    getPlayerStatus: (id) => players.get(id)!.status,
    supportsPlayerSampling: (id) => players.get(id)!.supportsSampling,
    listenToPlayerSamples(id, sample) {
      const player = players.get(id)!
      player.sample = sample
      command(id, { method: 'setAudioSamplingEnabled', args: [true] })
      return () => {
        player.sample = undefined
        command(id, { method: 'setAudioSamplingEnabled', args: [false] })
      }
    },
    playerPlay: (id) => command(id, { method: 'playerPlay', args: [] }),
    playerPause: (id) => command(id, { method: 'playerPause', args: [] }),
    playerSeek: (id, ...args) => call(id, { method: 'playerSeek', args }),
    playerReplace: (id, ...args) => command(id, { method: 'playerReplace', args }),
    removePlayer(id) {
      players.delete(id)
      command(id, { method: 'removePlayer', args: [] })
    },
    setPlayerNowPlayingInfo: (id, ...args) =>
      call(id, { method: 'setPlayerNowPlayingInfo', args }),
    clearPlayerNowPlayingInfo: (id) =>
      call(id, { method: 'clearPlayerNowPlayingInfo', args: [] }),
    setPlayerRate: (id, ...args) => command(id, { method: 'setPlayerRate', args }),
    setPlayerVolume: (id, ...args) => command(id, { method: 'setPlayerVolume', args }),
    setPlayerPan: (id, ...args) => command(id, { method: 'setPlayerPan', args }),
    setPlayerEqualizer: (id, ...args) =>
      command(id, { method: 'setPlayerEqualizer', args }),
    setPlayerMuted: (id, ...args) => command(id, { method: 'setPlayerMuted', args }),
    setPlayerLoop: (id, ...args) => command(id, { method: 'setPlayerLoop', args }),
    setPlayerPitchCorrection: (id, ...args) =>
      command(id, { method: 'setPlayerPitchCorrection', args }),
  })

  return (message: StageAudioEvent) => {
    if (message.event === 'result') {
      pending.get(message.request)?.(message.error)
      pending.delete(message.request)
      return
    }
    const player = players.get(message.id)
    if (!player) return
    if (message.event === 'sample') player.sample?.(message.sample)
    else {
      player.status = message.status
      player.supportsSampling = message.supportsSampling
    }
  }
}

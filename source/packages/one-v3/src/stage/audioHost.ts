import { createPlayer, type AudioPlayer } from '../platform/audio/player'
import type { StageAudioEvent, StageAudioRequest } from './audioProtocol'

export function hostStageAudio(send: (message: StageAudioEvent) => void) {
  const players = new Map<string, AudioPlayer>()
  const report = (id: string, player: AudioPlayer, error?: string) => {
    const { mute, error: playbackError, ...status } = player.getStatus()
    send({
      type: 'audio',
      id,
      event: 'status',
      supportsSampling: player.isAudioSamplingSupported,
      status: {
        ...status,
        paused: player.paused,
        muted: mute,
        volume: player.volume,
        shouldCorrectPitch: player.shouldCorrectPitch,
        error: error ?? playbackError ?? undefined,
      },
    })
  }

  return {
    receive(message: StageAudioRequest) {
      const { id } = message
      if (message.method === 'createPlayer') {
        const player = createPlayer(message.uri, message.options)
        players.set(id, player)
        player.addListener('playbackStatusUpdate', () => report(id, player))
        player.addListener('audioSampleUpdate', (sample) =>
          send({ type: 'audio', id, event: 'sample', sample }),
        )
        return
      }

      const player = players.get(id)
      if (!player) return
      const result = (request: number, operation: Promise<void>) => {
        void operation.then(
          () => {
            if (players.has(id)) report(id, player)
            send({ type: 'audio', id, event: 'result', request })
          },
          (error: unknown) =>
            send({ type: 'audio', id, event: 'result', request, error: String(error) }),
        )
      }
      try {
        switch (message.method) {
          case 'playerPlay':
            player.play()
            break
          case 'playerPause':
            player.pause()
            break
          case 'playerSeek':
            return result(message.request, player.seekTo(...message.args))
          case 'playerReplace':
            player.replace(message.args[0] ?? null)
            break
          case 'removePlayer':
            players.delete(id)
            player.remove()
            return
          case 'setPlayerNowPlayingInfo':
            return result(message.request, player.setNowPlayingInfo(...message.args))
          case 'clearPlayerNowPlayingInfo':
            return result(message.request, player.clearNowPlayingInfo())
          case 'setPlayerRate':
            player.setPlaybackRate(...message.args)
            break
          case 'setPlayerVolume':
            player.volume = message.args[0]
            break
          case 'setPlayerPan':
            player.pan = message.args[0]
            break
          case 'setPlayerEqualizer': {
            const [enabled, preamp, gains] = message.args
            player.setEqualizer({ enabled, preamp, gains })
            break
          }
          case 'setPlayerMuted':
            player.muted = message.args[0]
            break
          case 'setPlayerLoop':
            player.loop = message.args[0]
            break
          case 'setPlayerPitchCorrection':
            player.shouldCorrectPitch = message.args[0]
            break
          case 'setAudioSamplingEnabled':
            player.setAudioSamplingEnabled(...message.args)
            break
        }
        report(id, player)
      } catch (error) {
        if ('request' in message) {
          send({
            type: 'audio',
            id,
            event: 'result',
            request: message.request,
            error: String(error),
          })
        } else {
          report(id, player, String(error))
        }
      }
    },
    close() {
      for (const player of players.values()) player.remove()
      players.clear()
    },
  }
}

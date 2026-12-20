import { createPlayer } from '../platform/audio/player.native'
import type { AudioPlayer, AudioStatus } from '../platform/audio/types'
import type { SkinSound } from './types'

export function playSkinSound(sound: SkinSound) {
  let player: AudioPlayer | undefined
  try {
    const cue = createPlayer(sound.src)
    player = cue
    cue.volume = sound.volume ?? 1
    cue.addListener('playbackStatusUpdate', (status: AudioStatus) => {
      if (status.didJustFinish || status.error) cue.remove()
    })
    cue.play()
  } catch {
    player?.remove()
  }
}

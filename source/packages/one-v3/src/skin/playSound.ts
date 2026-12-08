import type { AudioPlayer, AudioStatus } from '../platform/audio/types'
import type { SkinSound } from './types'

export function playSound(sound: SkinSound, createPlayer: (src: string) => AudioPlayer) {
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

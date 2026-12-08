import { createPlayer } from '../platform/audio/player.native'
import { playSound } from './playSound'
import type { SkinSound } from './types'

export function playSkinSound(sound: SkinSound) {
  playSound(sound, createPlayer)
}

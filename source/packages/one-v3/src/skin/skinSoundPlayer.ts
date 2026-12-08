import { createPlayer } from '../platform/audio/player.ts'
import { playSound } from './playSound'
import type { SkinSound } from './types'

export function playSkinSound(sound: SkinSound) {
  if (typeof Audio === 'function') playSound(sound, createPlayer)
}

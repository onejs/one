import type { SkinSound } from './types'

export function playSkinSound(sound: SkinSound) {
  if (typeof Audio !== 'function' || !sound.src.trim()) return
  const cue = new Audio(sound.src)
  cue.volume = sound.volume ?? 1
  const release = () => {
    cue.removeAttribute('src')
    cue.load()
  }
  cue.onended = release
  void cue.play().then(() => {
    cue.onerror = release
  }, release)
}

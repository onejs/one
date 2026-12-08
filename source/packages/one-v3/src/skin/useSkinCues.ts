import { createContext, use, useLayoutEffect, useRef } from 'react'
import { Haptics } from './skinHaptic'
import type { CompiledSkinCue, SkinSound } from './types'

export const SkinSoundContext = createContext<((sound: SkinSound) => void) | null>(null)

export function useSkinCues(
  cues: readonly CompiledSkinCue[] | undefined,
  state: unknown,
) {
  const play = use(SkinSoundContext)
  const previous = useRef<{ cues: readonly CompiledSkinCue[]; matched: boolean[] }>(null)
  useLayoutEffect(() => {
    const before = previous.current
    if (!cues?.length) {
      previous.current = null
      return
    }
    const matched = cues.map(({ on }) => {
      const value: unknown =
        state && typeof state === 'object' ? Reflect.get(state, on.state) : undefined
      return value === (on.equals ?? true)
    })
    previous.current = { cues, matched }
    if (before?.cues === cues)
      cues.forEach(({ sound, haptic }, index) => {
        if (!matched[index] || before.matched[index]) return
        if (sound) play?.(sound)
        if (haptic === 'selection') Haptics.selection()
        else if (haptic) Haptics.impact(haptic)
      })
  }, [cues, play, state])
}

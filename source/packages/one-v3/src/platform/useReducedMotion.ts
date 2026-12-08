import { useSyncExternalStore } from 'react'

const preference = '(prefers-reduced-motion: reduce)'
let media: MediaQueryList | undefined

function query() {
  if (typeof window === 'undefined' || !window.matchMedia) return undefined
  return (media ??= window.matchMedia(preference))
}

function listen(notify: () => void) {
  const match = query()
  match?.addEventListener('change', notify)
  return () => match?.removeEventListener('change', notify)
}

const snapshot = () => query()?.matches ?? false
const serverSnapshot = () => false

export function useReducedMotion(): boolean {
  return useSyncExternalStore(listen, snapshot, serverSnapshot)
}

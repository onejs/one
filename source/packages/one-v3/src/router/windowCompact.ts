import { useSyncExternalStore } from 'react'

export const compactWindowWidth = 768
const query = `(width < ${compactWindowWidth}px)`

export function useCompactWebWindow(enabled = true) {
  return useSyncExternalStore(
    enabled ? observeCompactWidth : observeNothing,
    enabled ? snapshot : regularWidth,
    regularWidth,
  )
}

function observeCompactWidth(change: () => void) {
  if (typeof globalThis.window?.matchMedia !== 'function') return observeNothing()
  const media = window.matchMedia(query)
  media.addEventListener('change', change)
  return () => media.removeEventListener('change', change)
}

function snapshot() {
  return (
    typeof globalThis.window?.matchMedia === 'function' &&
    window.matchMedia(query).matches
  )
}

function regularWidth() {
  return false
}

function observeNothing() {
  return () => {}
}

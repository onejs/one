import { useSyncExternalStore } from 'react'

// below 600px wide an adaptive dialog or popup presents as a bottom sheet
const COMPACT_WIDTH = '(width < 600px)'

function observeCompactWidth(change: () => void) {
  const media = window.matchMedia(COMPACT_WIDTH)
  media.addEventListener('change', change)
  return () => media.removeEventListener('change', change)
}

function compactWidth() {
  return window.matchMedia(COMPACT_WIDTH).matches
}

const regularWidth = () => false
const observeNothing = () => () => {}

// whether the window is compact, read only for an adaptive presentation
export function useCompactWidth(adaptive: boolean) {
  return useSyncExternalStore(
    adaptive ? observeCompactWidth : observeNothing,
    adaptive ? compactWidth : regularWidth,
    regularWidth,
  )
}

import { useEffect, useSyncExternalStore } from 'react'
import type { ZoomLayer } from './layer'

// the zoom layer registers here when it loads, with the first Zoom.Source or the
// first zoomed screen without one, so a stack that never zooms never loads it or
// the value engine it springs with
let layer: typeof ZoomLayer | undefined
const listeners = new Set<() => void>()

export function provideZoomLayer(component: typeof ZoomLayer) {
  layer = component
  for (const listener of listeners) listener()
}

function subscribe(listener: () => void) {
  listeners.add(listener)
  return () => void listeners.delete(listener)
}

const current = () => layer
const load = () => import('./layer')

export function useZoomLayer(needed: boolean) {
  const loaded = useSyncExternalStore(subscribe, current, current)
  useEffect(() => {
    if (needed && !layer) void load()
  }, [needed])
  return loaded
}

import { useSyncExternalStore } from 'react'
import type { DevMenuOptions } from './types'

let options: DevMenuOptions = {}
const listeners = new Set<() => void>()

export function configureDevMenu(next: DevMenuOptions) {
  options = { ...options, ...next }
  for (const listener of listeners) listener()
}

function devMenuOptions(): DevMenuOptions {
  return options
}

export function devMenuEnabled(current: DevMenuOptions = options): boolean {
  return current.enabled ?? process.env.NODE_ENV === 'development'
}

function subscribe(listener: () => void) {
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

export function useDevMenuOptions(): DevMenuOptions {
  return useSyncExternalStore(subscribe, devMenuOptions, devMenuOptions)
}

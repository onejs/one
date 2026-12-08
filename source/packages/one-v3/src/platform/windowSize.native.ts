import { observeDeviceMetrics } from '@one/runtime/native/style-viewport'
import { useSyncExternalStore } from 'react'
import type {} from '@one/runtime/native/hostCallContract'

type WindowSize = Readonly<{ width: number; height: number }>

let current: WindowSize | undefined
const listeners = new Set<() => void>()

observeDeviceMetrics(({ window: { width, height } }) => {
  if (current?.width === width && current.height === height) return
  current = { width, height }
  for (const listener of listeners) listener()
})

export function readWindowSize(): WindowSize {
  if (!current) {
    const { width, height } = __peachCall('deviceMetrics').window
    current = { width, height }
  }
  return current
}

function subscribe(listener: () => void) {
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

function subscribeNothing() {
  return () => {}
}

export function useWindowSize(): WindowSize {
  return useSyncExternalStore(subscribe, readWindowSize)
}

export function useWindowWidth(enabled = true): number {
  return useSyncExternalStore(enabled ? subscribe : subscribeNothing, () =>
    enabled ? readWindowSize().width : 0,
  )
}

export function useWindowHeight(enabled = true): number {
  return useSyncExternalStore(enabled ? subscribe : subscribeNothing, () =>
    enabled ? readWindowSize().height : 0,
  )
}

export function useWindowWidthAtLeast(breakpoint: number, enabled = true): boolean {
  return useSyncExternalStore(
    enabled ? subscribe : subscribeNothing,
    () => enabled && readWindowSize().width >= breakpoint,
  )
}

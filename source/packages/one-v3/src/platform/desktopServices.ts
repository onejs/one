import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import {
  currentDesktopAppState,
  onAppleAppState,
} from '@one/runtime/one/apple-app-services'
import { useSyncExternalStore } from 'react'

export const AppState = Object.freeze({
  current: currentDesktopAppState,
  get: async () => currentDesktopAppState(),
  subscribe: onAppleAppState,
})

function readSystemScheme() {
  return styleViewport().dark ? 'dark' : 'light'
}

export function useSystemScheme() {
  return useSyncExternalStore(observeStyleViewport, readSystemScheme)
}

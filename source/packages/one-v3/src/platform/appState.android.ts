import { listenToDeviceEvent } from '@one/runtime/native/device-events'
import type { AppStateService } from './appStateContract'

declare global {
  function __peachCall(op: 'appState'): 'active' | 'background'
}

function current() {
  return __peachCall('appState')
}

export const AppState: AppStateService = Object.freeze({
  current,
  get: async () => current(),
  subscribe(listener: Parameters<AppStateService['subscribe']>[0]) {
    return listenToDeviceEvent('appStateDidChange', () => listener(current()))
  },
})

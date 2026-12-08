import { AppState as NativeAppState } from 'react-native'
import type { ApplicationState, AppStateService } from './appStateContract'

function current(): ApplicationState | null {
  const state = NativeAppState.currentState
  if (state == null) return null
  switch (state) {
    case 'active':
    case 'background':
    case 'inactive':
    case 'unknown':
    case 'extension':
      return state
    default:
      return 'unknown'
  }
}

export const AppState: AppStateService = Object.freeze({
  current,
  get: async () => current(),
  subscribe(listener: (state: ApplicationState) => void) {
    const subscription = NativeAppState.addEventListener('change', listener)
    return () => subscription.remove()
  },
})

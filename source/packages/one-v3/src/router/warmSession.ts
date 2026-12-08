import type { NavigationSession } from './navigationSession'
import type { createWarmState, prepareRestoredRoute, WarmStateStorage } from './warmState'

export const storageKey = '__one_warm_state_v1__'
export const activeWarmState: {
  current?: ReturnType<typeof createWarmState> & {
    prepareRestoredRoute: typeof prepareRestoredRoute
    connectWeb(navigation: NavigationSession): (() => void) | undefined
  }
  failed: boolean
} = { failed: false }

export function browserStorage() {
  try {
    return typeof window === 'undefined' ? undefined : window.localStorage
  } catch {
    return undefined
  }
}

export function forgetSavedState(storage: WarmStateStorage | undefined) {
  try {
    storage?.removeItem(storageKey)
  } catch {
    return
  }
}

export function markRouteError() {
  if (activeWarmState.current) activeWarmState.current.markError()
  else {
    activeWarmState.failed = true
    forgetSavedState(browserStorage())
  }
}

export function recoverRoute() {
  activeWarmState.failed = false
  activeWarmState.current?.recover()
}

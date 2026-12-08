import type { ApplicationState, AppStateService } from './appStateContract'

export type { ApplicationState, AppStateService } from './appStateContract'

function current() {
  return typeof document !== 'undefined' && document.visibilityState === 'hidden'
    ? 'background'
    : 'active'
}

export const AppState: AppStateService = Object.freeze({
  current,
  get: async () => current(),
  subscribe(listener: (state: ApplicationState) => void) {
    if (typeof document === 'undefined') return () => {}

    const onChange = () => listener(current())
    document.addEventListener('visibilitychange', onChange)
    return () => document.removeEventListener('visibilitychange', onChange)
  },
})

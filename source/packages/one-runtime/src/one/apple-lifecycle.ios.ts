export type AppleAppState = 'active' | 'background' | 'inactive'

const listeners = new Set<(state: AppleAppState) => void>()
let lastState: AppleAppState | undefined

declare global {
  function __peachCall(op: 'appleAppState'): AppleAppState
  var peachAppleAppStateChanged: (state: AppleAppState) => void
}

globalThis.peachAppleAppStateChanged = (state) => {
  if (state === lastState) return
  lastState = state
  for (const listener of [...listeners]) listener(state)
}

function currentAppleAppState(): AppleAppState {
  return __peachCall('appleAppState')
}

function onAppleAppState(listener: (state: AppleAppState) => void) {
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

export const AppState = Object.freeze({
  get: async () => currentAppleAppState(),
  current: currentAppleAppState,
  subscribe: onAppleAppState,
})

export function onAppleAppDeactivation(listener: () => void) {
  return onAppleAppState((state) => {
    if (state !== 'active') listener()
  })
}

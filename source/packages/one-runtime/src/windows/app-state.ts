export type WindowsAppState = 'active' | 'inactive' | 'background'

declare global {
  var peachWindowsAppState: {
    current(): WindowsAppState
    subscribe(listener: (state: WindowsAppState) => void): () => void
  }
}

export const AppState = Object.freeze({
  current: () => globalThis.peachWindowsAppState.current(),
  get: async () => globalThis.peachWindowsAppState.current(),
  subscribe: (listener: (state: WindowsAppState) => void) =>
    globalThis.peachWindowsAppState.subscribe(listener),
})

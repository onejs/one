import { listenToDeviceEvent } from '../native/device-events'
import type { AppleAppState } from './apple-lifecycle.ios'

function subscribe(module: unknown, event: string, receive: (payload: unknown) => void) {
  if (
    !module ||
    typeof module !== 'object' ||
    !('addListener' in module) ||
    typeof module.addListener !== 'function' ||
    !('removeListeners' in module) ||
    typeof module.removeListeners !== 'function'
  )
    throw new Error(`native app service does not publish ${event}`)
  module.addListener(event)
  const detach = listenToDeviceEvent(event, receive)
  const removeListeners = module.removeListeners.bind(module)
  return () => {
    if (detach()) removeListeners(1)
  }
}

export function appleLinking() {
  const module = globalThis.nativeModuleProxy.LinkingManager
  if (
    !module ||
    typeof module !== 'object' ||
    !('getInitialURL' in module) ||
    typeof module.getInitialURL !== 'function' ||
    !('openURL' in module) ||
    typeof module.openURL !== 'function'
  )
    throw new Error('native linking is unavailable')
  const getInitialURL = module.getInitialURL.bind(module)
  const openURL = module.openURL.bind(module)
  return {
    async initialURL() {
      const result: unknown = await getInitialURL()
      if (result === null || typeof result === 'string') return result
      throw new Error('native linking returned an invalid launch URL')
    },
    async open(href: string) {
      await openURL(href)
    },
    subscribe(receive: (url: string) => void) {
      return subscribe(module, 'url', (payload) => {
        if (
          payload &&
          typeof payload === 'object' &&
          'url' in payload &&
          typeof payload.url === 'string'
        )
          receive(payload.url)
      })
    },
  }
}

export function onAppleAppDeactivation(receive: () => void) {
  return onAppleAppState((state) => {
    if (state !== 'active') receive()
  })
}

export function currentDesktopAppState(): AppleAppState {
  const module = globalThis.nativeModuleProxy.AppState
  if (
    !module ||
    typeof module !== 'object' ||
    !('getCurrentAppState' in module) ||
    typeof module.getCurrentAppState !== 'function'
  )
    throw new Error('desktop app state is unavailable')
  let state: AppleAppState | undefined
  module.getCurrentAppState((payload: unknown) => {
    state = appleAppState(payload)
  })
  if (!state) throw new Error('desktop host returned invalid app state')
  return state
}

function appleAppState(payload: unknown): AppleAppState | undefined {
  if (
    payload &&
    typeof payload === 'object' &&
    'app_state' in payload &&
    (payload.app_state === 'active' ||
      payload.app_state === 'background' ||
      payload.app_state === 'inactive')
  )
    return payload.app_state
}

export function onAppleAppState(receive: (state: AppleAppState) => void) {
  return subscribe(
    globalThis.nativeModuleProxy.AppState,
    'appStateDidChange',
    (payload) => {
      const state = appleAppState(payload)
      if (state) receive(state)
    },
  )
}

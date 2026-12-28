import { startDevBundle } from '../native/dev-bundle'
import type {} from '@one/runtime/android/root'

declare const ONE_ANDROID_DEV_BUNDLE_URL: string

function showError(message: string) {
  __peachCall('error', message)
  __peachCall(
    'showAlert',
    undefined,
    message,
    'Reload',
    'Dismiss',
    undefined,
    undefined,
    true,
    (action, button) => {
      if (action === 'buttonClicked' && button === -1) globalThis.__oneNativeHost.reload()
    },
  )
}

startDevBundle(
  ONE_ANDROID_DEV_BUNDLE_URL,
  () => {
    const dispose = globalThis.peachDisposeDevRoot
    globalThis.peachDisposeDevRoot = undefined
    dispose?.()
  },
  showError,
)

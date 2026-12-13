import type {} from '@one/runtime/android/root'

declare const ONE_ANDROID_DEV_BUNDLE_URL: string

const fetchBundle = globalThis.fetch
let disconnect: (() => void) | undefined
let loading = false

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
      if (action === 'buttonClicked' && button === -1) void load()
    },
  )
}

async function load() {
  if (loading) return
  loading = true
  try {
    const response = await fetchBundle(ONE_ANDROID_DEV_BUNDLE_URL).catch(() => undefined)
    if (!response) {
      showError(
        `Can't reach one dev at ${new URL(ONE_ANDROID_DEV_BUNDLE_URL).host}. Start one dev, then reload.`,
      )
      return
    }
    const code = await response.text()
    if (!response.ok)
      throw new Error(code || `Bundle request failed (${response.status})`)
    disconnect?.()
    disconnect = undefined
    const dispose = globalThis.peachDisposeDevRoot
    globalThis.peachDisposeDevRoot = undefined
    dispose?.()
    ;(0, eval)(code)
  } catch (error) {
    showError(error instanceof Error ? error.stack || error.message : String(error))
  } finally {
    loading = false
  }
}

globalThis.__oneNativeHost = {
  bundleURL: ONE_ANDROID_DEV_BUNDLE_URL,
  reload: () => void load(),
  error: showError,
  onConnect: (close) => {
    disconnect = close
  },
}
void load()

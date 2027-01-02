// safari, and any web view on iOS. chromium also names AppleWebKit in its user agent.
export function isWebKit() {
  // the native game has no navigator.
  const userAgent = globalThis.navigator?.userAgent ?? ''
  return (
    /\bAppleWebKit\//.test(userAgent) &&
    !/\b(?:Chrome|HeadlessChrome|Chromium)\//.test(userAgent)
  )
}

// a native app run in the simulator gets react native's navigator, which names no browser.
// its device still does: webkit answers 'apple' here, chromium on a mac 'metal-3'.
export function isWebKitDevice(device: GPUDevice) {
  return isWebKit() || device.adapterInfo?.architecture === 'apple'
}

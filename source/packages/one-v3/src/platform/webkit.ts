// safari, and any web view on iOS. chromium also names AppleWebKit in its user agent.
export function isWebKit() {
  // the native game has no navigator.
  const userAgent = globalThis.navigator?.userAgent ?? ''
  return (
    /\bAppleWebKit\//.test(userAgent) &&
    !/\b(?:Chrome|HeadlessChrome|Chromium)\//.test(userAgent)
  )
}

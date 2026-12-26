import { createDesktopCore } from '../core/ios/native-core'
import { mountWindowRoot } from '../one/window-root'

declare global {
  var peachDisposeWindowsRoot: (() => void) | undefined
  var peachWindowsStartupFailed: (error: unknown) => void
}

export function mountWindowsRoot() {
  const root = mountWindowRoot(createDesktopCore('windows'), globalThis.peachDevice)
  globalThis.peachDisposeWindowsRoot = root.close
  globalThis.peachTick = root.dispatch
  return root
}

import '@one/runtime/windows/native-controls'
import { AppState } from '../platform/desktopServices'
import { desktopServices } from './desktopPlatform'

export * from './appShared.desktop'
export { useWindowSize } from '../platform/windowSize.native'

export const platform = 'windows'
export const One = /* @__PURE__ */ Object.freeze({
  platform,
  ...desktopServices,
  AppState,
})

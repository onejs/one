import { openSettings as openAndroidSettings } from '@one/runtime/android/navigation'
import { androidLinking as Linking } from '@one/runtime/android/navigation'
import { AppState } from '../platform/appState.native'
import { Keyboard } from '../platform/keyboard.android'
import { LocalAuthentication } from '../platform/local-authentication/host'
import { Passkeys } from '../platform/passkeys/host'
import { platformServices } from '../platform/platformServices'

export * from '../router/nativeRoot.android'
export { route, type ValidationResult } from '../router/index'
export * from './appShared.native'
export { getImageSize } from '@one/runtime/android/image-loader'
export * from '../platform/color/scheme.native'
export { getSystemScheme, useSystemScheme } from '../platform/color/scheme.ui.android'
export { systemColor } from '../platform/color/systemColor'
export * from '../platform/platformServices'
export { style } from '../style'
export { useWindowSize } from '../platform/windowSize.native'
export { ErrorBoundary } from '../router/ErrorBoundary.native'
export { createApp } from '../router/nativeEntry.android'
export { useFonts } from '../platform/fonts/index.native'
export {
  useSizeClass,
  getSizeClass,
  useHinge,
  getHinge,
  onHingeChange,
  useReservedRegions,
  useReservedRegionsReady,
  useWindowSegments,
  useSpanning,
} from '../platform/adaptive/index.native'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { SFSymbolName } from '../platform/types'
export type * from '../platform/publicTypes'

const openSettings: () => Promise<void> = openAndroidSettings

export const One = Object.freeze({
  platform: 'android',
  openSettings,
  ...platformServices,
  AppState,
  Keyboard,
  Linking,
  LocalAuthentication,
  Passkeys,
})

export const { platform } = One

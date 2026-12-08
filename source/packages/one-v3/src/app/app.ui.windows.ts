import { AppState } from '@one/runtime/windows/app-state'
import * as windows from '@one/runtime/windows/native-controls'
import { AppInfo } from '../platform/app-info/index.ts'
import { Keyboard } from '../platform/keyboard.desktop'
import { Profiler } from '../platform/profiler/index.ts'
import { openSettings } from '../platform/settingsUnavailable'
import { Storage } from '../platform/storage/localStorage'

export * from './appShared.native'
export * from '../router/index.ts'
export { route, type ValidationResult } from '../router/index.ts'
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export { systemColor } from '../platform/color/systemColor'
export { useSystemScheme } from '../platform/desktopServices'
export { useWindowSize } from '../platform/windowSize.native'
export { useHeaderHeight } from '@one/runtime/ios/stack-header-contexts'
export { style } from '../style'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type * from '../platform/publicTypes'

export const One = Object.freeze({
  platform: 'windows',
  openSettings,
  AppInfo,
  AppState,
  Keyboard,
  Profiler,
  Storage,
  Linking: Object.freeze({ open: (href: string) => __peachCall('openURL', href) }),
})
export const { platform, Linking } = One

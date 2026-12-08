import { AppInfo } from '../platform/app-info/index.ts'
import { Audio } from '../platform/audio/index.linux'
import { Clipboard } from '../platform/clipboard/index.linux'
import { AppState } from '../platform/desktopServices'
import { DocumentPicker } from '../platform/document-picker/index.linux'
import { Haptics } from '../platform/haptics/index.ts'
import { Keyboard } from '../platform/keyboard.desktop'
import { LaunchScreen } from '../platform/launchScreen/index.ts'
import { Notifications } from '../platform/notifications/index.linux'
import { Profiler } from '../platform/profiler/index.ts'
import { openSettings } from '../platform/settingsUnavailable'
import { Storage } from '../platform/storage/index.linux'
import { Updates } from '../platform/updates/index.ts'
import { Zoom } from '../platform/zoom/source.tsx'

export * from './appShared.native'
export * from '../router/index.ts'
export { route, type ValidationResult } from '../router/index'
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export { useSystemScheme } from '../platform/desktopServices'
export { systemColor } from '../platform/color/systemColor.ts'
export { useWindowSize } from '../platform/windowSize.linux'
export { onLinuxDesktopEvent } from '@one/runtime/linux/desktop-events'
export * from '../desktop/index'
export { getImageSize } from '../platform/imageSize.linux'
export { style } from '../style'
export { useHeaderHeight } from '@one/runtime/ios/stack-header-contexts'
export type { GesturePlan } from '../platform/gestures.native'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { SFSymbolName } from '../platform/types'
export type * from '../platform/publicTypes'

export const platform = 'linux'
export const One = /* @__PURE__ */ Object.freeze({
  platform,
  openSettings,
  AppInfo,
  AppState,
  Audio,
  Clipboard,
  DocumentPicker,
  Haptics,
  Keyboard,
  Zoom,
  LaunchScreen,
  Notifications,
  Profiler,
  Linking: Object.freeze({ open: (href: string) => globalThis.peachOpenLinuxLink(href) }),
  Storage,
  Updates,
})

export const { Linking } = One

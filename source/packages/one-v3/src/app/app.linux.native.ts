import { AppInfo } from '../platform/app-info/index.ts'
import { AppState } from '../platform/appState.native'
import { Audio } from '../platform/audio/index.linux'
import { Clipboard } from '../platform/clipboard/index.linux'
import { DocumentPicker } from '../platform/document-picker/index.linux'
import { Haptics } from '../platform/haptics/index.ts'
import { Keyboard } from '../platform/keyboard.desktop'
import { LaunchScreen } from '../platform/launchScreen/index.ts'
import { Notifications } from '../platform/notifications/index.linux'
import { Profiler } from '../platform/profiler/index.ts'
import { openSettings } from '../platform/settingsUnavailable'
import { Storage } from '../platform/storage/index.linux'
import { Updates } from '../platform/updates/index.ts'
import { Zoom } from '../platform/zoom/source'

export * from '../router/nativeNavigation.native'
export { route, type ValidationResult } from '../router/index'
export { Link, useLinkTo, type LinkProps } from '../router/Link'
export * from './appShared.native'
export * from '../platform/color/scheme.native'
export { useWindowSize } from '../platform/windowSize.linux'
export { ErrorBoundary } from '../router/ErrorBoundary.native'
export { onLinuxDesktopEvent } from '@one/runtime/linux/desktop-events'
export * from '../desktop/index'
export { getImageSize } from '../platform/imageSize.linux'
export { systemColor } from '../platform/color/systemColor'
export { style } from '../style'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { SFSymbolName } from '../platform/types'
export type * from '../platform/publicTypes'

export const One = Object.freeze({
  platform: 'linux',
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
export * from '../commands'

export const { Linking, platform } = One

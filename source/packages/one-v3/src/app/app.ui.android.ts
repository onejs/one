import { openSettings as openAndroidSettings } from '@one/runtime/android/navigation'
import { androidLinking as Linking, openShare } from '@one/runtime/android/navigation'
import { AppIcon } from '../platform/app-icon/plain.android'
import { appIdentity } from '../platform/app-info/identity'
import { AppState } from '../platform/appState.android'
import { Audio } from '../platform/audio/index.native'
import { Browser } from '../platform/browser/plain.android'
import { Clipboard } from '../platform/clipboard/plain.android'
import { DocumentPicker } from '../platform/document-picker/plain.android'
import { FileSystem } from '../platform/file-system/plain.android'
import { Haptics } from '../platform/haptics/plain.android'
import { ImagePicker } from '../platform/image-picker/plain.android'
import { Keyboard } from '../platform/keyboard.android'
import { LanguageModel } from '../platform/language-model/host.android'
import { LaunchScreen } from '../platform/launchScreen/index.plain'
import { LocalAuthentication } from '../platform/local-authentication/host'
import { Motion } from '../platform/motion/plain.android'
import { Notifications } from '../platform/notifications/host.android'
import { Passkeys } from '../platform/passkeys/host'
import { Profiler } from '../platform/profiler/index.ts'
import {
  ScreenCapture,
  usePreventScreenCapture,
} from '../platform/screen-capture/plain.android'
import { SecureStore } from '../platform/secure-store/plain.android'
import { SpeechSynthesis } from '../platform/speech-synthesis/plain.android'
import { Speech } from '../platform/speech/plain.android'
import { Storage } from '../platform/storage/plain.android'
import { createNativeUpdates } from '../platform/updates/nativeUpdates'
import { Zoom } from '../platform/zoom/source.tsx'
import type { AppInfo as AppInfoApi, InstalledApp } from '../platform/app-info/types'

export * from './appShared.native'
export { getImageSize } from '@one/runtime/android/image-loader'
export { useFonts } from '../platform/fonts/plain.android'
export {
  useAudioPlayer,
  useAudioPlayerStatus,
  useAudioSampleListener,
} from '../platform/audio/hooks'
export type {
  GestureEvent,
  GesturePlan,
  GestureSource,
  GestureWheelEvent,
  PointerBatch,
  WheelPanOptions,
} from '../platform/gestures.native'
export * from '../platform/color/scheme.ui.android'
export {
  getSizeClass,
  useReservedRegions,
  useReservedRegionsReady,
  useSizeClass,
  useSpanning,
  useWindowSegments,
} from '../platform/adaptive/plain.android'
export { systemColor } from '../platform/color/systemColor'
export { useWindowSize } from '../platform/windowSize.native'
export { style } from '../style'
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export * from '../router/hooks'
export { Link, Redirect, useLinkTo, type LinkProps } from '../router/Link'
export { href } from '../router/routeTypes'
export {
  NamedSlot,
  Slot,
  closeIntercept,
  router,
  routerStore,
  useIsFocused,
  useIsRestored,
  useNavigationContainerRef,
} from '../router/routeContext'
export { useLoader, useLoaderState } from '../router/loaders'
export {
  useSafeAreaCornerRadius,
  useSafeAreaFrame,
  useSafeAreaInsets,
} from '../router/safeArea'
export { Presentations } from '../router/Presentations'
export { Stack, Protected, useStack, type StackScreenOptions } from '../router/Stack'
export { NativeTabs, Tabs, useTabs } from '../router/Tabs'
export { Split, useSplit } from '../router/Split'
export { InactiveBoundary, useInactive } from '../router/inactive'
export { useHeaderHeight } from '@one/runtime/ios/stack-header-contexts'
export {
  clearWarmState,
  configureWarmState,
  flushWarmState,
  getHydratedWarmState,
  hydrateWarmInitialLoad,
  isWarmRoutePreloadPending,
  registerWarmStateSource,
  scheduleWarmStatePersist,
  waitForWarmRoutePreload,
  type WarmStateEnvelope,
  type WarmStateSource,
  type WarmStateStorage,
} from '../router/warmState'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { ErrorBoundaryProps } from '../router/routeModules'
export type { Href, OneRouter } from '../router/routeTypes'
export type { Endpoint } from '../router/routeUtilities'
export type { Middleware } from '../router/requestHelpers'
export type { ScrollEvent, ScrollHandle } from '../platform/Scroll'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type * from '../platform/publicTypes'

type AndroidAppInfo = InstalledApp & Pick<AppInfoApi, 'bundleURL'>

declare global {
  function __peachCall(op: 'androidAppInfo'): AndroidAppInfo
}

let appInfo: AndroidAppInfo | undefined
const readAppInfo = () => (appInfo ??= Object.freeze(__peachCall('androidAppInfo')))

export const AppInfo: AppInfoApi = Object.freeze({
  ...appIdentity,
  get version() {
    return readAppInfo().version
  },
  get build() {
    return readAppInfo().build
  },
  get applicationId() {
    return readAppInfo().applicationId
  },
  get bundleURL() {
    return readAppInfo().bundleURL
  },
})

const Updates = /* @__PURE__ */ createNativeUpdates(() => globalThis.__oneAndroidUpdates)

const openSettings: () => Promise<void> = openAndroidSettings

export const One = /* @__PURE__ */ Object.freeze({
  platform: 'android',
  openSettings,
  AppIcon,
  AppInfo,
  AppState,
  Audio,
  Browser,
  Clipboard,
  DocumentPicker,
  FileSystem,
  Haptics,
  ImagePicker,
  Keyboard,
  LanguageModel,
  LaunchScreen,
  Linking,
  LocalAuthentication,
  Motion,
  Notifications,
  Passkeys,
  openShare,
  Profiler,
  ScreenCapture,
  SecureStore,
  Speech,
  SpeechSynthesis,
  Storage,
  Updates,
  Zoom,
})

export { openShare, usePreventScreenCapture }
export const { platform } = One

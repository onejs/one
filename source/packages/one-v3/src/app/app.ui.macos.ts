import { AppIcon } from '../platform/app-icon/index.macos'
import { AppInfo } from '../platform/app-info/index.macos.ts'
import { AppTracking } from '../platform/app-tracking/plain.apple'
import { Audio } from '../platform/audio/index.macos'
import { Battery } from '../platform/battery/index.native'
import { Brightness } from '../platform/brightness/index.macos'
import { Browser } from '../platform/browser/index.macos'
import { Calendar } from '../platform/calendar/index.native'
import { Clipboard } from '../platform/clipboard/index.native'
import { Crypto } from '../platform/crypto/index.plain.ios'
import { AppState } from '../platform/desktopServices'
import { DeviceAttestation } from '../platform/device-attestation/plain.apple'
import { Device } from '../platform/device/index.native'
import { DocumentPicker } from '../platform/document-picker/index.native'
import { OneError } from '../platform/errors'
import { FileSystem } from '../platform/file-system/index.plain.ios'
import { Haptics } from '../platform/haptics/index.macos'
import { ImagePicker } from '../platform/image-picker/plain.macos'
import { KeepAwake } from '../platform/keep-awake/index.native'
import { Keyboard } from '../platform/keyboard.desktop'
import { LanguageModel } from '../platform/language-model/host.apple'
import { LaunchScreen } from '../platform/launchScreen/index.macos'
import { Linking } from '../platform/linking.macos'
import { LocalAuthentication } from '../platform/local-authentication/index.native'
import { Localization } from '../platform/localization/index.native'
import { Network } from '../platform/network/index.native'
import { Notifications } from '../platform/notifications/index.native'
import { Open } from '../platform/open/index.plain.ios'
import { Passkeys } from '../platform/passkeys/host'
import { Print } from '../platform/print/index.native'
import { Profiler } from '../platform/profiler/index.ts'
import { ProtectedStore } from '../platform/protected-store/index.native'
import { ScreenCapture } from '../platform/screen-capture/index.macos'
import { SecureStore } from '../platform/secure-store/index.plain.ios'
import { openSettings } from '../platform/settingsUnavailable'
import { Share } from '../platform/share/index.native'
import { SpeechSynthesis } from '../platform/speech-synthesis/plain.macos'
import { Speech } from '../platform/speech/plain.macos'
import { Storage } from '../platform/storage/index.plain.ios'
import {
  AppIntents,
  Auth,
  BackgroundTasks,
  Barometer,
  Contacts,
  ImageManipulator,
  LightSensor,
  Location,
  MapServices,
  Motion,
  Pedometer,
  PhotoLibrary,
  Purchases,
  QuickActions,
  ScreenOrientation,
  ShareTarget,
  StoreReview,
} from '../platform/unavailable.macos'
import { Updates } from '../platform/updates/index.macos'
import { Zoom } from '../platform/zoom/source.tsx'

export * from './appShared.native'
export { getImageSize } from '@one/runtime/one/image-size.apple'
export * from '../desktop/index'
export * from '../router/index.ts'
export { route, type ValidationResult } from '../router/index'
export { AESEncryptionKey, AESSealedData } from '../platform/crypto/index.plain.ios'
export * from '../platform/color/scheme.ui.macos'
export {
  useAudioPlayer,
  useAudioPlayerStatus,
  useAudioSampleListener,
} from '../platform/audio/hooks'
export { ErrorBoundary } from '../router/ErrorBoundary.web'
export { useFonts } from '../platform/fonts/plain.macos'
export {
  useBatteryLevel,
  useBatteryState,
  useLowPowerMode,
  usePowerState,
} from '../platform/battery/index.native'
export { useKeepAwake } from '../platform/keep-awake/index.native'
export { useCalendars, useLocales } from '../platform/localization/index.native'
export { useNetworkState } from '../platform/network/index.native'
export { usePreventScreenCapture } from '../platform/screen-capture/index.macos'
export { systemColor } from '../platform/color/systemColor.ios'
export { useSizeClass } from '../platform/adaptive/fixed'
export { useWindowSize } from '../platform/windowSize.ios'
export { style } from '../style'
export { useHeaderHeight, useTabBarHeight } from '@one/runtime/ios/stack-header-contexts'
export type { GesturePlan } from '../platform/gestures.native'
export type { MotionStyle, Value } from '../platform/valueNamespace'
export type { OneProjectOptions } from '@one/bundler/project-options'
export type { SFSymbolName } from '../platform/types'

export const One = Object.freeze({
  platform: 'macos',
  openSettings,
  ...Open,
  AppIntents,
  Auth,
  BackgroundTasks,
  Barometer,
  Contacts,
  ImageManipulator,
  LightSensor,
  Location,
  MapServices,
  Motion,
  Pedometer,
  PhotoLibrary,
  Purchases,
  QuickActions,
  ScreenOrientation,
  ShareTarget,
  StoreReview,
  AppIcon,
  AppInfo,
  AppState,
  AppTracking,
  Audio,
  Battery,
  Brightness,
  Browser,
  Calendar,
  Clipboard,
  Crypto,
  Device,
  DeviceAttestation,
  DocumentPicker,
  Error: OneError,
  FileSystem,
  Haptics,
  ImagePicker,
  KeepAwake,
  Keyboard,
  LanguageModel,
  LaunchScreen,
  Linking,
  LocalAuthentication,
  Localization,
  Network,
  Notifications,
  Passkeys,
  Print,
  ProtectedStore,
  ScreenCapture,
  Profiler,
  SecureStore,
  Share,
  Speech,
  SpeechSynthesis,
  Zoom,
  Storage,
  Updates,
})

export const { openShare } = Open

export const { platform } = One

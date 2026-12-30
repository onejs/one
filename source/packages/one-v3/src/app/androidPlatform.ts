import { openSettings as openAndroidSettings } from '@one/runtime/android/navigation'
import { androidLinking as Linking, openShare } from '@one/runtime/android/navigation'
import { AppIcon } from '../platform/app-icon/plain.android'
import { appIdentity } from '../platform/app-info/identity'
import { Audio } from '../platform/audio/index.native'
import { BackgroundTasks } from '../platform/background-tasks/plain.android'
import { Battery } from '../platform/battery/index.native'
import { Brightness } from '../platform/brightness/index.native'
import { Browser } from '../platform/browser/plain.android'
import { Calendar } from '../platform/calendar/plain.android'
import { Clipboard } from '../platform/clipboard/plain.android'
import { Contacts } from '../platform/contacts/plain.android'
import { Crypto } from '../platform/crypto/plain.android'
import { DeviceAttestation } from '../platform/device-attestation/plain.android'
import { Device } from '../platform/device/index.native'
import { DocumentPicker } from '../platform/document-picker/plain.android'
import { OneError } from '../platform/errors'
import { FileSystem } from '../platform/file-system/plain.android'
import { Haptics } from '../platform/haptics/plain.android'
import { ImageManipulator } from '../platform/image-manipulator/plain.android'
import { ImagePicker } from '../platform/image-picker/plain.android'
import { KeepAwake } from '../platform/keep-awake/index.native'
import { Keyboard } from '../platform/keyboard.android'
import { LanguageModel } from '../platform/language-model/host.android'
import { LaunchScreen } from '../platform/launchScreen/index.plain'
import { LocalAuthentication } from '../platform/local-authentication/host'
import { Localization } from '../platform/localization/index.native'
import { Location } from '../platform/location/plain.android'
import { MapServices } from '../platform/map-services/plain.android'
import { Motion } from '../platform/motion/plain.android'
import { Network } from '../platform/network/index.native'
import { Notifications } from '../platform/notifications/host.android'
import { Passkeys } from '../platform/passkeys/host'
import { PhotoLibrary } from '../platform/photo-library/plain.android'
import { Print } from '../platform/print/plain.android'
import { Profiler } from '../platform/profiler/index.ts'
import { ProtectedStore } from '../platform/protected-store/index.native'
import { Purchases } from '../platform/purchases/plain.android'
import { QuickActions } from '../platform/quick-actions/plain.android'
import {
  ScreenCapture,
  usePreventScreenCapture,
} from '../platform/screen-capture/plain.android'
import { ScreenOrientation } from '../platform/screen-orientation/plain.android'
import { SecureStore } from '../platform/secure-store/plain.android'
import { ShareTarget } from '../platform/share-target/plain.android'
import { Share } from '../platform/share/index.native'
import { SpeechSynthesis } from '../platform/speech-synthesis/plain.android'
import { Speech } from '../platform/speech/plain.android'
import { Storage } from '../platform/storage/plain.android'
import { StoreReview } from '../platform/store-review/plain.android'
import { createNativeUpdates } from '../platform/updates/nativeUpdates'
import { Zoom } from '../platform/zoom/source.tsx'
import type { AppInfo as AppInfoApi, InstalledApp } from '../platform/app-info/types'

// One's Android platform, the same for both Android hosts: services answer through
// the activity's @one/* calls
export * from '../platform/color/scheme.ui.android'
export {
  getSizeClass,
  useReservedRegions,
  useReservedRegionsReady,
  useSizeClass,
  useSpanning,
  useWindowSegments,
} from '../platform/adaptive/plain.android'
export {
  useBatteryLevel,
  useBatteryState,
  useLowPowerMode,
  usePowerState,
} from '../platform/battery/index.native'
export { AESEncryptionKey, AESSealedData } from '../platform/crypto/plain.android'
export { useKeepAwake } from '../platform/keep-awake/index.native'
export { useCalendars, useLocales } from '../platform/localization/index.native'
export { useNetworkState } from '../platform/network/index.native'
export { useFonts } from '../platform/fonts/plain.android'
export {
  useAudioPlayer,
  useAudioPlayerStatus,
  useAudioSampleListener,
} from '../platform/audio/hooks'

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

export const androidServices = /* @__PURE__ */ Object.freeze({
  openSettings,
  AppIcon,
  AppInfo,
  Audio,
  BackgroundTasks,
  Browser,
  Calendar,
  Clipboard,
  Contacts,
  DeviceAttestation,
  DocumentPicker,
  Error: OneError,
  FileSystem,
  Haptics,
  ImageManipulator,
  ImagePicker,
  Keyboard,
  LanguageModel,
  LaunchScreen,
  Linking,
  LocalAuthentication,
  Location,
  MapServices,
  Motion,
  Notifications,
  Passkeys,
  PhotoLibrary,
  openShare,
  Print,
  Profiler,
  ProtectedStore,
  Purchases,
  QuickActions,
  ScreenCapture,
  ScreenOrientation,
  SecureStore,
  ShareTarget,
  Speech,
  SpeechSynthesis,
  Battery,
  Brightness,
  Crypto,
  Device,
  KeepAwake,
  Localization,
  Network,
  Share,
  StoreReview,
  Storage,
  Updates,
  Zoom,
})

export { openShare, usePreventScreenCapture }

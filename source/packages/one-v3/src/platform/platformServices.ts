import { AppIcon } from './app-icon/index'
import { AppInfo } from './app-info/index'
import { AppIntents } from './app-intents/index'
import { AppTracking } from './app-tracking/index'
import { Audio } from './audio/index'
import { Auth } from './auth/index'
import { BackgroundTasks } from './background-tasks/index'
import { Barometer } from './barometer/index'
import { Battery } from './battery/index'
import { Brightness } from './brightness/index'
import { Browser } from './browser/index'
import { Calendar } from './calendar/index'
import { Clipboard } from './clipboard/index'
import { Crypto } from './crypto/index'
import { DeviceAttestation } from './device-attestation/index'
import { Device } from './device/index'
import { DocumentPicker } from './document-picker/index'
import { OneError } from './errors'
import { FileSystem } from './file-system/index'
import { Haptics } from './haptics/index'
import { ImageManipulator } from './image-manipulator/index'
import { ImagePicker } from './image-picker/index'
import { KeepAwake } from './keep-awake/index'
import { LanguageModel } from './language-model/index'
import { LaunchScreen } from './launchScreen/index'
import { LightSensor } from './light-sensor/index'
import { LocalAuthentication } from './local-authentication/index'
import { Localization } from './localization/index'
import { Location } from './location/index'
import { MapServices } from './map-services/index'
import { Motion } from './motion/index'
import { Network } from './network/index'
import { Notifications } from './notifications/index'
import { openShare } from './open/index'
import { Passkeys } from './passkeys/index'
import { Pedometer } from './pedometer/index'
import { PhotoLibrary } from './photo-library/index'
import { Print } from './print/index'
import { Profiler } from './profiler/index'
import { ProtectedStore } from './protected-store/index'
import { Purchases } from './purchases/index'
import { QuickActions } from './quick-actions/index'
import { ScreenCapture } from './screen-capture/index'
import { ScreenOrientation } from './screen-orientation/index'
import { SecureStore } from './secure-store/index'
import { ShareTarget } from './share-target/index'
import { Share } from './share/index'
import { SpeechSynthesis } from './speech-synthesis/index'
import { Speech } from './speech/index'
import { Storage } from './storage/index'
import { StoreReview } from './store-review/index'
import { Updates } from './updates/index'

export {
  useAudioPlayer,
  useAudioPlayerStatus,
  useAudioSampleListener,
} from './audio/hooks'
export {
  useBatteryLevel,
  useBatteryState,
  useLowPowerMode,
  usePowerState,
} from './battery/index'
export { AESEncryptionKey, AESSealedData } from './crypto/index'
export { useKeepAwake } from './keep-awake/index'
export { useCalendars, useLocales } from './localization/index'
export { useNetworkState } from './network/index'
export { usePreventScreenCapture } from './screen-capture/index'

export { openShare } from './open/index'

export const platformServices = {
  AppIcon,
  AppInfo,
  AppIntents,
  AppTracking,
  Audio,
  Auth,
  BackgroundTasks,
  Barometer,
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
  ImageManipulator,
  ImagePicker,
  KeepAwake,
  LanguageModel,
  LaunchScreen,
  LightSensor,
  LocalAuthentication,
  Localization,
  Location,
  MapServices,
  Motion,
  Network,
  Notifications,
  Passkeys,
  Pedometer,
  PhotoLibrary,
  Print,
  Profiler,
  ProtectedStore,
  Purchases,
  QuickActions,
  ScreenCapture,
  ScreenOrientation,
  SecureStore,
  Share,
  ShareTarget,
  Speech,
  SpeechSynthesis,
  Storage,
  StoreReview,
  Updates,
  openShare,
}

import { Audio } from '../platform/audio/index.linux'
import { Browser } from '../platform/browser/index.linux'
import { DocumentPicker } from '../platform/document-picker/index.linux'
import { Notifications } from '../platform/notifications/index.linux'
import { SecureStore } from '../platform/secure-store/index.linux'
import { desktopServices } from './desktopPlatform'

export const linuxServices = {
  ...desktopServices,
  Audio,
  Browser,
  DocumentPicker,
  Notifications,
  SecureStore,
}

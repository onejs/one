import { Audio } from '../platform/audio/index.linux'
import { DocumentPicker } from '../platform/document-picker/index.linux'
import { Notifications } from '../platform/notifications/index.linux'
import { desktopServices } from './desktopPlatform'

export const linuxServices = {
  ...desktopServices,
  Audio,
  DocumentPicker,
  Notifications,
}

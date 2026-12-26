import { Audio } from '../platform/audio/index.linux'
import { DocumentPicker } from '../platform/document-picker/index.linux'
import { Haptics } from '../platform/haptics/index.ts'
import { LaunchScreen } from '../platform/launchScreen/index.ts'
import { Notifications } from '../platform/notifications/index.linux'
import { Updates } from '../platform/updates/index.ts'
import { Zoom } from '../platform/zoom/source.tsx'
import { desktopServices } from './desktopPlatform'

export const linuxServices = {
  ...desktopServices,
  Audio,
  DocumentPicker,
  Haptics,
  LaunchScreen,
  Notifications,
  Updates,
  Zoom,
}

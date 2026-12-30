import { AppInfo } from '../platform/app-info/index.ts'
import { Clipboard } from '../platform/clipboard/index.desktop'
import { OneError } from '../platform/errors'
import { Haptics } from '../platform/haptics/index.ts'
import { Keyboard } from '../platform/keyboard.desktop'
import { LaunchScreen } from '../platform/launchScreen/index.ts'
import { Linking } from '../platform/linking.desktop'
import { Profiler } from '../platform/profiler/index.ts'
import { openSettings } from '../platform/settingsUnavailable'
import { Storage } from '../platform/storage/localStorage'
import { Updates } from '../platform/updates/index.ts'
import { Zoom } from '../platform/zoom/source.tsx'
import type {} from '@one/runtime/native/hostCallContract'

export const desktopServices = {
  openSettings,
  AppInfo: Object.freeze({
    ...AppInfo,
    get bundleURL() {
      return __peachCall('bundleURL') || null
    },
  }),
  Clipboard,
  Error: OneError,
  Haptics,
  Keyboard,
  LaunchScreen,
  Linking,
  Profiler,
  Storage,
  Updates,
  Zoom,
}

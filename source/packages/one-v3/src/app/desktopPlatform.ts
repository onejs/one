import { AppInfo } from '../platform/app-info/index.ts'
import { Clipboard } from '../platform/clipboard/index.desktop'
import { Keyboard } from '../platform/keyboard.desktop'
import { Linking } from '../platform/linking.desktop'
import { Profiler } from '../platform/profiler/index.ts'
import { openSettings } from '../platform/settingsUnavailable'
import { Storage } from '../platform/storage/localStorage'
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
  Keyboard,
  Linking,
  Profiler,
  Storage,
}

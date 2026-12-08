import { createLinuxApp } from './linuxEntry'
import { SafeAreaRoot } from './safeAreaUI.desktop'

export function createApp(options: Parameters<typeof createLinuxApp>[0]) {
  return createLinuxApp(options, SafeAreaRoot)
}

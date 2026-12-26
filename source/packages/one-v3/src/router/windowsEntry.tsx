import { mountWindowsRoot } from '@one/runtime/windows/root'
import { prepareDesktopRoot } from './desktopEntry'
import { SafeAreaRoot } from './safeAreaUI.desktop'

export async function createApp(options: Parameters<typeof prepareDesktopRoot>[0]) {
  const root = mountWindowsRoot()
  root.render(await prepareDesktopRoot(options, SafeAreaRoot))
}

import { mountWindowsRoot } from '@one/runtime/windows/root'
import { prepareDesktopRoot } from './desktopEntry'
import { SafeAreaRoot } from './safeAreaUI.desktop'

export async function createApp(options: Parameters<typeof prepareDesktopRoot>[0]) {
  const root = mountWindowsRoot()
  const path = process.env.ONE_TEST_CONNECTION ? process.env.ONE_TEST_PATH : undefined
  root.render(await prepareDesktopRoot(options, SafeAreaRoot, path))
}

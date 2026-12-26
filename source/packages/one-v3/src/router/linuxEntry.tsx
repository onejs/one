import { installLinuxWindowRenderer, mountLinuxRoot } from '@one/runtime/linux/root'
import { CommandWindow } from '../commands/react'
import { configureDesktop, DesktopWindow } from '../desktop/runtime'
import { prepareDesktopRoot } from './desktopEntry'
import type { DesktopDeclaration } from '../desktop/definitions'
import type { NativeRootWrapper } from './routeContext'

export async function createLinuxApp(
  options: Parameters<typeof prepareDesktopRoot>[0] & { desktop?: DesktopDeclaration },
  Providers: NativeRootWrapper,
) {
  const { desktop } = options
  if (!desktop) {
    const root = mountLinuxRoot()
    root.render(
      await prepareDesktopRoot(
        options,
        Providers,
        process.env.ONE_LINUX_HEADLESS_SOCKET ? process.env.ONE_TEST_PATH : undefined,
      ),
    )
    return
  }
  installLinuxWindowRenderer(async (id, path) => (
    <DesktopWindow.Provider value={id}>
      <CommandWindow.Provider value={id}>
        {await prepareDesktopRoot(options, Providers, path)}
      </CommandWindow.Provider>
    </DesktopWindow.Provider>
  ))
  configureDesktop(desktop, 'linux')
  globalThis.peachDesktopStart()
}

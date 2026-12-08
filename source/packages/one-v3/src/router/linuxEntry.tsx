import { installLinuxWindowRenderer, startLinuxRoot } from '@one/runtime/linux/root'
import { CommandWindow } from '../commands/react'
import { configureDesktop, DesktopWindow } from '../desktop/runtime'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeLoaderTransport } from './nativeLoader'
import {
  Root,
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import type { DesktopDeclaration } from '../desktop/definitions'

export async function createLinuxApp(
  {
    routes,
    manifest,
    routerRoot,
    preload,
    wrapper: Wrapper,
    desktop,
  }: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> & {
    preload?: readonly string[]
    wrapper?: NativeRootWrapper
    desktop?: DesktopDeclaration
  },
  Providers: NativeRootWrapper,
) {
  async function prepare(path?: string) {
    const runtime = createRouterRuntime({
      routes,
      manifest,
      routerRoot,
      isClient: true,
      path,
      loaderTransport: nativeLoaderTransport,
    })
    await Promise.all(preload?.map((file) => runtime.modules.load(file)) ?? [])
    await prepareNativeInitialRoute(runtime)
    const app = (
      <Root
        isClient
        routes={routes}
        runtime={runtime}
        connect={(navigation) =>
          navigation.attach({ open: globalThis.peachOpenLinuxLink })
        }
      />
    )
    return <Providers>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</Providers>
  }
  if (!desktop) {
    startLinuxRoot(
      await prepare(
        process.env.ONE_LINUX_HEADLESS_SOCKET ? process.env.ONE_TEST_PATH : undefined,
      ),
    )
    return
  }
  installLinuxWindowRenderer(async (id, path) => (
    <DesktopWindow.Provider value={id}>
      <CommandWindow.Provider value={id}>{await prepare(path)}</CommandWindow.Provider>
    </DesktopWindow.Provider>
  ))
  configureDesktop(desktop, 'linux')
  globalThis.peachDesktopStart()
}

import { mountWindowsRoot } from '@one/runtime/windows/root'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeLoaderTransport } from './nativeLoader'
import {
  Root,
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import { SafeAreaRoot } from './safeAreaUI.desktop'

export async function createApp({
  routes,
  manifest,
  routerRoot,
  preload,
  wrapper: Wrapper,
}: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> & {
  preload?: readonly string[]
  wrapper?: NativeRootWrapper
}) {
  const root = mountWindowsRoot()
  const runtime = createRouterRuntime({
    routes,
    manifest,
    routerRoot,
    isClient: true,
    loaderTransport: nativeLoaderTransport,
  })
  await Promise.all(preload?.map((file) => runtime.modules.load(file)) ?? [])
  await prepareNativeInitialRoute(runtime)
  const app = <Root isClient routes={routes} runtime={runtime} />
  root.render(<SafeAreaRoot>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</SafeAreaRoot>)
}

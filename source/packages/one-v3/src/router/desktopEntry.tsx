import './desktopAppearance.css'
import { openLink } from '../platform/linking.desktop'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeLoaderTransport } from './nativeLoader'
import {
  Root,
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'

export async function prepareDesktopRoot(
  {
    routes,
    manifest,
    routerRoot,
    preload,
    wrapper: Wrapper,
  }: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> & {
    preload?: readonly string[]
    wrapper?: NativeRootWrapper
  },
  Providers: NativeRootWrapper,
  path?: string,
) {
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
      connect={(navigation) => navigation.attach({ open: openLink })}
    />
  )
  return <Providers>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</Providers>
}

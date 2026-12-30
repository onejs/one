import { androidLinking as Linking } from '@one/runtime/android/navigation'
import { androidSceneReady, startAndroidRoot } from '@one/runtime/android/root'
import { onReactRenderError } from '@one/runtime/web/react-client'
import { setAndroidAppearance } from '../platform/androidService'
import { getUserScheme } from '../platform/color/scheme.ui.android'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeRouteHref, type OneLinkingConfig } from './nativeLinks'
import { nativeLoaderTransport } from './nativeLoader'
import {
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import { connectSystemBack } from './systemBack'
import type {} from '../platform/updates/nativeUpdates'
import type { Navigation } from './navigation'
import type { ComponentType, ReactNode } from 'react'

interface Options extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
  preload?: readonly string[]
  linking?: OneLinkingConfig
  wrapper?: NativeRootWrapper
}

export async function startAndroidApp(
  { routes, manifest, routerRoot, linking, preload, wrapper: Wrapper }: Options,
  Root: ComponentType<RootProps>,
  wrap: (app: ReactNode) => ReactNode,
  plain: boolean,
  connectBack: (navigation: Navigation) => () => void = (navigation) =>
    connectSystemBack(navigation).remove,
) {
  onReactRenderError((_, caught) => {
    if (!caught) globalThis.__oneAndroidUpdates?.startupFailed()
  })
  const scene = await androidSceneReady(plain)
  const url = await Linking.initialURL()
  const runtime = createRouterRuntime({
    routes,
    manifest,
    routerRoot,
    isClient: true,
    path: url ? nativeRouteHref(url, linking) : undefined,
    loaderTransport: nativeLoaderTransport,
  })
  await Promise.all(
    (preload ?? runtime.manifest.layouts.map(({ file }) => file)).map((file) =>
      runtime.modules.load(file),
    ),
  )
  await prepareNativeInitialRoute(runtime)

  function connect(navigation: Navigation) {
    // an update on trial counts as launched once its first route renders
    const unsubscribeCommit = navigation.subscribeToCommit(() =>
      globalThis.__oneAndroidUpdates?.markLaunchSuccessful(),
    )
    const detach = navigation.attach({
      open: (href) => void Linking.open(href).catch(console.error),
    })
    const unsubscribeLinks = Linking.subscribe((url) => {
      const href = nativeRouteHref(url, linking)
      if (href !== undefined && href !== navigation.entry().location.href)
        void navigation.push(href).catch(console.error)
    })
    const removeBack = connectBack(navigation)
    return () => {
      unsubscribeCommit()
      removeBack()
      unsubscribeLinks()
      detach()
    }
  }

  const app = <Root routes={routes} runtime={runtime} connect={connect} isClient />
  startAndroidRoot(wrap(Wrapper ? <Wrapper>{app}</Wrapper> : app), scene)
  // android keeps even a temporary override across launches. restore after providers mount.
  setAndroidAppearance(getUserScheme().setting)
}

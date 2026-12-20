import {
  androidLinking as Linking,
  setAndroidBackHandler,
} from '@one/runtime/android/navigation'
import { androidSceneReady, startAndroidRoot } from '@one/runtime/android/root'
import { NativeViews } from '@one/runtime/react-native/native-views'
import { BackHandler, DeviceEventEmitter } from 'react-native'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeRouteHref, type OneLinkingConfig } from './nativeLinks'
import { nativeLoaderTransport } from './nativeLoader'
import { Root } from './nativeRoot.android'
import {
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import { systemBack } from './systemBack'
import type {} from '../platform/updates/nativeUpdates'
import type { Navigation } from './navigation'

interface Options extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
  preload?: readonly string[]
  linking?: OneLinkingConfig
  wrapper?: NativeRootWrapper
}

export async function createApp({
  routes,
  manifest,
  routerRoot,
  linking,
  preload,
  wrapper: Wrapper,
}: Options) {
  await androidSceneReady()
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
      if (href !== undefined) void navigation.push(href).catch(console.error)
    })
    const back = BackHandler.addEventListener('hardwareBackPress', () => {
      const action = systemBack(navigation)
      action?.()
      return action !== undefined
    })
    // every back press goes through react native's BackHandler, which returns unhandled ones to the
    // activity; the predictive animation only plays when this router will handle it
    const updateBack = () =>
      setAndroidBackHandler(
        (phase) => {
          if (phase === 3) DeviceEventEmitter.emit('hardwareBackPress')
        },
        systemBack(navigation) !== undefined,
      )
    const unsubscribe = navigation.subscribe(updateBack)
    updateBack()
    return () => {
      unsubscribeCommit()
      unsubscribe()
      setAndroidBackHandler(null)
      back.remove()
      unsubscribeLinks()
      detach()
    }
  }

  const app = <Root routes={routes} runtime={runtime} connect={connect} isClient />
  startAndroidRoot(<NativeViews>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</NativeViews>)
}

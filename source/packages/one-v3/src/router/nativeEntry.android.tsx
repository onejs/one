import { androidLinking as Linking } from '@one/runtime/android/navigation'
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
import { connectSystemBack } from './systemBack'
import type {} from '../platform/updates/nativeUpdates'
import type { Navigation } from './navigation'

interface Options extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
  preload?: readonly string[]
  linking?: OneLinkingConfig
  wrapper?: NativeRootWrapper
}

// react native asks the newest listener first, so the router's own is added before any of the app's.
// it keeps one entry per handler
const appBack = { handlers: new Set<unknown>(), changed() {}, router: () => false }
BackHandler.addEventListener('hardwareBackPress', () => appBack.router())
const addBackListener = BackHandler.addEventListener
BackHandler.addEventListener = (name, handler) => {
  const subscription = addBackListener(name, handler)
  appBack.handlers.add(handler)
  appBack.changed()
  return {
    remove() {
      subscription.remove()
      appBack.handlers.delete(handler)
      appBack.changed()
    },
  }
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
    const back = connectSystemBack(navigation, {
      listening: () => appBack.handlers.size > 0,
      press: () => DeviceEventEmitter.emit('hardwareBackPress'),
    })
    appBack.router = back.press
    appBack.changed = back.changed
    return () => {
      unsubscribeCommit()
      appBack.changed = () => {}
      appBack.router = () => false
      back.remove()
      unsubscribeLinks()
      detach()
    }
  }

  const app = <Root routes={routes} runtime={runtime} connect={connect} isClient />
  startAndroidRoot(<NativeViews>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</NativeViews>)
}

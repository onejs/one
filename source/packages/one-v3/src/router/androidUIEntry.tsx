import { AndroidStack } from '@one/runtime/android/native-stack'
import {
  androidLinking as Linking,
  setAndroidBackHandler,
} from '@one/runtime/android/navigation'
import { androidSceneReady, startAndroidRoot } from '@one/runtime/android/root'
import { nativeCssColor } from '@one/runtime/ios/native-color'
import { PictureInPictureHost } from '../platform/ui/PictureInPicture.plain.android'
import { createAndroidTabsHost } from './androidTabsHost'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeRouteHref, type OneLinkingConfig } from './nativeLinks'
import { nativeLoaderTransport } from './nativeLoader'
import {
  Root,
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import { SafeAreaRoot } from './safeAreaRoot.native'
import { StackHostContext } from './Stack'
import { systemBack } from './systemBack'
import { TabsHostContext } from './tabsHostContext'
import type {} from '../platform/updates/nativeUpdates'
import type { Navigation } from './navigation'

interface Options extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
  preload?: readonly string[]
  linking?: OneLinkingConfig
  wrapper?: NativeRootWrapper
}

const AndroidTabsHost = createAndroidTabsHost({
  resolveColor(color) {
    const rgba = typeof color === 'string' ? nativeCssColor(color) : undefined
    return rgba === undefined ? undefined : (rgba << 24) | (rgba >>> 8)
  },
  resolveImage: (source) => (typeof source === 'string' ? { uri: source } : undefined),
})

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
      if (href !== undefined && href !== navigation.entry().location.href)
        void navigation.push(href).catch(console.error)
    })
    const updateBack = () => setAndroidBackHandler(systemBack(navigation) ? onBack : null)
    function onBack(phase: number) {
      if (phase === 3) systemBack(navigation)?.()
    }
    const unsubscribe = navigation.subscribe(updateBack)
    updateBack()
    return () => {
      unsubscribeCommit()
      unsubscribe()
      setAndroidBackHandler(null)
      unsubscribeLinks()
      detach()
    }
  }

  const app = <Root routes={routes} runtime={runtime} connect={connect} isClient />
  startAndroidRoot(
    <SafeAreaRoot>
      <StackHostContext value={AndroidStack}>
        <TabsHostContext value={AndroidTabsHost}>
          {Wrapper ? <Wrapper>{app}</Wrapper> : app}
          <PictureInPictureHost />
        </TabsHostContext>
      </StackHostContext>
    </SafeAreaRoot>,
    true,
  )
}

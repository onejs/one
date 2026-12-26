import { installMacWindowRenderer } from '@one/runtime/macos/window-root'
import { appleLinking, onAppleAppDeactivation } from '@one/runtime/one/apple-app-services'
import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'
import {
  reportAppleFirstRouteRendered,
  reportAppleRoute,
} from '@one/runtime/one/apple-route.ios'
import { startAppleRoot } from '@one/runtime/one/start-apple-root'
import { onReactRenderError } from '@one/runtime/web/react-client'
import { CommandWindow } from '../commands/react'
import { attachCommandFocus } from '../commands/runtime'
import { configureDesktop, DesktopWindow, windowOpened } from '../desktop/runtime'
import { prepareNativeInitialRoute } from './initialRoute'
import { nativeRouteHref, type OneLinkingConfig } from './nativeLinks'
import { nativeLoaderTransport } from './nativeLoader'
import { rootNavigationState } from './navigationState'
import {
  createRouterRuntime,
  type NativeRootWrapper,
  type RootProps,
} from './routeContext'
import { prepareRestoredRoute, getWarmState, type WarmStateStorage } from './warmState'
import type { DesktopDeclaration } from '../desktop/definitions'
import type { Navigation } from './navigation'
import type { NativeViewHost } from '@one/runtime/native/nativeViewContract'
import type { PrepareAppleRoot } from '@one/runtime/one/appleRootContract'
import type { ComponentType } from 'react'

export type AppleRootProps = RootProps & {
  NativeView?: NativeViewHost
  headless?: boolean
  wrapper?: NativeRootWrapper
}

interface Options extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
  platform?: 'ios' | 'macos'
  preload?: readonly string[]
  linking?: OneLinkingConfig
  restoreStorage?: WarmStateStorage
  desktop?: DesktopDeclaration
  wrapper?: NativeRootWrapper
}

export function createAppleApp(
  {
    platform = 'ios',
    routes,
    preload,
    manifest,
    routerRoot,
    linking,
    restoreStorage,
    desktop,
    wrapper,
  }: Options,
  Root: ComponentType<AppleRootProps>,
  watchDeactivation: typeof onAppleAppDeactivation,
) {
  const warmState = getWarmState()
  warmState.bindNativeStorage(restoreStorage)
  const links = platform === 'ios' ? appleLinkingIOS : appleLinking()
  const scheme = [linking?.scheme ?? []].flat()[0]
  const linkPrefix = scheme
    ? scheme.replace(/:\/+$/, '') + '://'
    : (linking?.prefixes?.[0] ?? '')
  const connect = (navigation: Navigation) => {
    // an update on trial counts as launched once, when the first route renders
    let firstRouteRendered = false
    const detach = navigation.attach({
      open: (href) => void links.open(href).catch(console.error),
    })
    let route = ''
    const reportRoute = () => {
      const { location } = navigation.entry()
      if (location.href === route) return
      route = location.href
      reportAppleRoute(
        location.match?.route.pattern ?? location.pathname,
        route,
        undefined,
        linkPrefix + route,
      )
    }
    const unsubscribeRoute = platform === 'ios' && navigation.subscribe(reportRoute)
    if (unsubscribeRoute) reportRoute()
    const unsubscribeCommit =
      platform === 'ios' &&
      navigation.subscribeToCommit(({ location }) => {
        if (!firstRouteRendered) {
          firstRouteRendered = true
          reportAppleFirstRouteRendered()
        }
        reportAppleRoute(
          location.match?.route.pattern ?? location.pathname,
          location.href,
          true,
        )
      })
    const unsubscribeLinks = links.subscribe(async (url, reset?: boolean) => {
      const href = nativeRouteHref(url, linking)
      if (href === undefined) return
      try {
        if (reset) {
          await navigation.replace('/')
          navigation.clearHistory()
          if (href === '/') return
        }
        // a link to the screen already showing leaves it, as a native app does.
        if (href === navigation.entry().location.href) return
        // one to a screen further back returns to it instead of stacking a copy.
        await navigation.navigate(href)
      } catch (error) {
        console.error(error)
      }
    })
    const save = () =>
      warmState.schedule(
        rootNavigationState(navigation.getSnapshot()),
        navigation.entry().location.href,
      )
    let crashedHref: string | undefined
    const unsubscribeRenderError = onReactRenderError(() => {
      crashedHref = navigation.entry().location.href
      warmState.markError()
    })
    const onNavigate = () => {
      if (crashedHref !== undefined && navigation.entry().location.href !== crashedHref) {
        crashedHref = undefined
        warmState.recover()
      }
      save()
    }
    const unsubscribe = warmState.enabled() && navigation.subscribe(onNavigate)
    const unsubscribeAppState =
      warmState.enabled() &&
      watchDeactivation(() => {
        if (warmState.isErrored()) return
        warmState.settle()
        save()
        warmState.flush()
      })
    const settle = warmState.enabled()
      ? setTimeout(() => {
          if (warmState.isErrored()) return
          warmState.settle()
          save()
        }, 5000)
      : undefined
    return () => {
      detach()
      if (unsubscribeRoute) unsubscribeRoute()
      if (unsubscribeCommit) unsubscribeCommit()
      unsubscribeLinks()
      unsubscribeRenderError()
      clearTimeout(settle)
      if (unsubscribe) unsubscribe()
      if (unsubscribeAppState) unsubscribeAppState()
      if (!warmState.isErrored()) {
        warmState.flush()
        warmState.settle()
      }
    }
  }

  async function prepare(
    { NativeView, headless }: Parameters<PrepareAppleRoot>[0],
    window?: { id: string; path: string },
  ) {
    const primary = !window || window.id === 'main'
    const initialURL = primary ? await links.initialURL() : null
    const path = (initialURL && nativeRouteHref(initialURL, linking)) || window?.path
    if (primary) warmState.hydrate()
    const saved = !primary || path !== undefined ? undefined : warmState.read()
    const runtime = createRouterRuntime({
      routes,
      manifest,
      routerRoot,
      isClient: true,
      path: path ?? saved?.path,
      loaderTransport: nativeLoaderTransport,
    })
    const layoutFiles =
      preload ??
      (platform === 'macos' ? runtime.manifest.layouts.map(({ file }) => file) : [])
    await Promise.all(layoutFiles.map((file) => runtime.modules.load(file)))
    let history: readonly string[] | undefined
    if (saved) {
      const href = await prepareRestoredRoute(runtime, saved.path)
      if (runtime.navigation.entry().location.href === href) history = saved.history
      else await runtime.navigation.replace(href)
    }
    await prepareNativeInitialRoute(runtime, history)
    const app = (
      <Root
        routes={routes}
        runtime={runtime}
        connect={primary ? connect : undefined}
        isClient
        NativeView={NativeView}
        headless={headless}
        wrapper={wrapper}
      />
    )
    return window ? (
      <DesktopWindow.Provider value={window.id}>
        <CommandWindow.Provider value={window.id}>{app}</CommandWindow.Provider>
      </DesktopWindow.Provider>
    ) : (
      app
    )
  }
  if (platform === 'macos' && desktop) {
    installMacWindowRenderer(async (id, path) => {
      const [app] = await Promise.all([prepare({}, { id, path }), windowOpened(id)])
      return app
    }, attachCommandFocus)
    configureDesktop(desktop)
  } else {
    startAppleRoot(platform, prepare)
  }
}

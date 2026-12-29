import { AppContext, useRenderRuntime, useRouteScope } from './routeRenderContext'
import {
  activeRuntime,
  NavigationStateContext,
  RouterRoot,
  RouteView,
  createManifestRuntime,
  entryScreen,
  sessionFor,
  subscribeToShell,
  subscribeToStore,
  useNavigationState,
  type AppRuntime,
  type NavigationSnapshot,
  type RootProps,
  type Runtime,
} from './routeRoot'
export { useRouteScope, type RouteScope } from './routeRenderContext'
export {
  ActiveLocationContext,
  RouterRoot,
  RouteView,
  useActiveLocation,
  useIsFocused,
  useNavigationState,
  type AppRuntime,
  type RootProps,
  type RouteViewProps,
} from './routeRoot'
import { createRouteManifest, projectRouteKey } from '@one/route-manifest'
import {
  startTransition,
  Suspense,
  useContext,
  useDeferredValue,
  useMemo,
  useState,
  useSyncExternalStore,
} from 'react'
import {
  Navigation,
  type Entry,
  type Location,
  type LoadingState,
  type NavigationOptions,
  type NavigationTarget,
} from './navigation'
import {
  dispatchNavigation,
  rootNavigationState,
  type NavigationAction,
  type NavigatorState,
} from './navigationState'
import { getSitemap, type SitemapType } from './sitemap'
import { singleRouteChain } from './stackState'
import { NestedTabStackContext } from './tabStackAdoption'
import type { NavigationSession } from './navigationSession'
import type { RouteModules } from './routeModules'
import type { Href } from './routeTypes'
import type { ValidationState as RouteValidationState } from './validateParams'
import type { ComponentType, ReactNode } from 'react'

function fullRuntime(app: Runtime) {
  return 'navigation' in app ? app : app.activate(Navigation)
}

function activeApp() {
  return activeRuntime && fullRuntime(activeRuntime)
}

export function useAppRuntime() {
  return fullRuntime(useRenderRuntime())
}

export function useValidationState() {
  const app = useContext(AppContext)
  const navigation = app && sessionFor(app)
  return useSyncExternalStore(
    navigation?.subscribeValidation ?? subscribeToValidationState,
    navigation?.getValidationState ?? routerValidationSnapshot,
    navigation?.getValidationState ?? (() => idleValidation),
  )
}

export function useSitemap(): SitemapType | null {
  const runtime = useContext(AppContext)
  const manifest = runtime?.manifest
  return useMemo(() => (manifest ? getSitemap(manifest) : null), [manifest])
}

export function useIsRestored() {
  const runtime = useContext(AppContext)
  const [restored] = useState(
    () => (runtime && sessionFor(runtime).active?.isRestoredLaunch()) ?? false,
  )
  return restored
}

export function isInterceptedNavigation(): boolean {
  return activeApp()?.navigation.entry().intercept !== undefined
}

export function closeIntercept(): boolean {
  const navigation = activeApp()?.navigation
  if (!navigation?.entry().intercept) return false
  navigation.back()
  return true
}

function currentRouter() {
  if (!activeRuntime) throw new Error('One routing requires a mounted Root')
  return fullRuntime(activeRuntime).navigation
}

interface NavigationContainerRef {
  readonly current: NavigationContainerRef | null
  isReady(): boolean
  getRootState(): NavigatorState | undefined
  canGoBack(): boolean
  goBack(): void
  dispatch(action: NavigationAction): void
}

const navigationRef: NavigationContainerRef = {
  get current() {
    return activeRuntime ? navigationRef : null
  },
  isReady: () => !!activeRuntime,
  getRootState: () =>
    activeRuntime &&
    rootNavigationState(fullRuntime(activeRuntime).navigation.getSnapshot()),
  canGoBack: () => activeApp()?.navigation.canGoBack() ?? false,
  goBack: () => activeApp()?.navigation.back(),
  dispatch: (action: NavigationAction) =>
    activeRuntime && dispatchNavigation(fullRuntime(activeRuntime).navigation, action),
}

export function useNavigationContainerRef() {
  return navigationRef
}

export function subscribeToRootState(
  navigation: Navigation,
  listener: (state: NavigatorState) => void,
) {
  return navigation.subscribe(() =>
    listener(rootNavigationState(navigation.getSnapshot())),
  )
}

export function redirect(path: Href, _status?: number) {
  void router.navigate(path)
}

export const router = {
  push: (...args: Parameters<Navigation['push']>) => currentRouter().push(...args),
  replace: (...args: Parameters<Navigation['replace']>) =>
    currentRouter().replace(...args),
  navigate: (...args: Parameters<Navigation['navigate']>) =>
    currentRouter().navigate(...args),
  back: () => currentRouter().back(),
  canGoBack: () => activeApp()?.navigation.canGoBack() ?? false,
  canDismiss: () => activeApp()?.navigation.canDismiss() ?? false,
  dismiss: (count?: number) => currentRouter().dismiss(count),
  dismissAll: () => currentRouter().dismissAll(),
  clearHistory: () => currentRouter().clearHistory(),
  setParams: (...args: Parameters<Navigation['setParams']>) =>
    currentRouter().setParams(...args),
  subscribe: (listener: (state: NavigatorState) => void) =>
    subscribeToRootState(currentRouter(), listener),
  onLoadState: (listener: (state: LoadingState) => void) =>
    currentRouter().onLoadState(listener),
}

function linkTo(href: NavigationTarget, event?: string, options?: NavigationOptions) {
  const navigation = currentRouter()
  const change =
    event === 'PUSH'
      ? navigation.push
      : event === 'REPLACE'
        ? navigation.replace
        : navigation.navigate
  return change(href, options)
}

export const routerStore = /* @__PURE__ */ (() => ({
  navigationRef,
  navigate: router.navigate,
  push: router.push,
  replace: router.replace,
  goBack: router.back,
  canGoBack: router.canGoBack,
  dismiss: router.dismiss,
  dismissAll: router.dismissAll,
  canDismiss: router.canDismiss,
  setParams: router.setParams,
  subscribeToStore,
  /** @internal */
  subscribeToCommit,
  subscribeToRootState: router.subscribe,
  subscribeToLoadingState: router.onLoadState,
  get rootState() {
    return navigationRef.getRootState()
  },
  get routeInfo() {
    return routeInfoSnapshot()
  },
  rootStateSnapshot: navigationRef.getRootState,
  routeInfoSnapshot,
  snapshot: routerSnapshot,
  useOneRouter,
  useStoreRootState,
  useStoreRouteInfo,
  getValidationState: routerValidationSnapshot,
  subscribeToValidationState,
  useValidationState,
  preloadRoute(href: string, injectCSS = false) {
    const runtime = activeApp()
    const location = runtime?.navigation.resolve(href)
    if (location?.match)
      return runtime?.preload(location, injectCSS ? undefined : 'prefetch')
  },
  linkTo,
}))()

interface RouteInfo {
  unstable_globalHref: string
  pathname: string
  readonly params: Location['params']
  segments: string[]
  isIndex: boolean
}

const routeInfoCache = new WeakMap<Location, RouteInfo>()

function routeInfoSnapshot() {
  const location = activeApp()?.navigation.entry().location
  return location && getRouteInfo(location)
}

function getRouteInfo(location: Location) {
  const cached = routeInfoCache.get(location)
  if (cached) return cached
  const route = location.match?.route
  const info: RouteInfo = {
    unstable_globalHref: location.href,
    pathname: location.pathname,
    params: location.params,
    segments: (route?.pattern ?? location.pathname).split('/').filter(Boolean),
    isIndex:
      route?.pattern === '/' ||
      (route !== undefined && /(?:^|\/)index(?:\+[^.]+)?\./.test(route.file)),
  }
  routeInfoCache.set(location, info)
  return info
}

interface RouterSnapshot {
  rootState: NavigatorState | undefined
  routeInfo: RouteInfo | undefined
  navigationRef: NavigationContainerRef
  linkTo: typeof linkTo
}

const routerSnapshots = new WeakMap<NavigatorState, RouterSnapshot>()
const emptyRouterSnapshot: RouterSnapshot = {
  rootState: undefined,
  routeInfo: undefined,
  navigationRef,
  linkTo,
}

function routerSnapshotFromState(state: NavigationSnapshot): RouterSnapshot {
  const rootState = rootNavigationState(state)
  const existing = routerSnapshots.get(rootState)
  if (existing) return existing
  const snapshot = {
    rootState,
    routeInfo: getRouteInfo(state.entries[state.index].location),
    navigationRef,
    linkTo,
  }
  routerSnapshots.set(rootState, snapshot)
  return snapshot
}

function routerSnapshot(runtime = activeRuntime): RouterSnapshot {
  if (!runtime) return emptyRouterSnapshot
  return routerSnapshotFromState(sessionFor(runtime).getSnapshot())
}

function useRouterSnapshot() {
  const contextual = useContext(NavigationStateContext)
  const external = useSyncExternalStore(
    contextual ? subscribeToShell : subscribeToStore,
    () => (contextual ? emptyRouterSnapshot : routerSnapshot(activeRuntime)),
    () => emptyRouterSnapshot,
  )
  return contextual ? routerSnapshotFromState(contextual) : external
}

function useStoreRootState() {
  return useRouterSnapshot().rootState
}

function useStoreRouteInfo() {
  return useRouterSnapshot().routeInfo
}

function useOneRouter() {
  return useDeferredValue(useRouterSnapshot())
}

export declare namespace routerStore {
  export type ValidationState = RouteValidationState
}

const idleValidation: RouteValidationState = { status: 'idle' }

function routerValidationSnapshot() {
  return activeRuntime ? sessionFor(activeRuntime).getValidationState() : idleValidation
}

function subscribeToActiveNavigation(
  subscribe: (
    navigation: NavigationSession | undefined,
    previous: NavigationSession | undefined,
  ) => (() => void) | undefined,
) {
  let navigation: NavigationSession | undefined
  let detach: (() => void) | undefined
  function connect() {
    const next = activeRuntime && sessionFor(activeRuntime)
    if (navigation === next) return
    const previous = navigation
    detach?.()
    navigation = next
    detach = subscribe(next, previous)
  }
  connect()
  const unsubscribe = subscribeToStore(connect)
  return () => {
    unsubscribe()
    detach?.()
  }
}

function subscribeToCommit(listener: (entry: Entry) => void) {
  return subscribeToActiveNavigation((navigation) =>
    navigation?.subscribeToCommit(listener),
  )
}

function subscribeToValidationState(listener: (state: RouteValidationState) => void) {
  return subscribeToActiveNavigation((navigation, previous) => {
    const before = previous?.getValidationState() ?? idleValidation
    const detach = navigation?.subscribeValidation(() =>
      listener(routerValidationSnapshot()),
    )
    const current = routerValidationSnapshot()
    if (current !== before) listener(current)
    return detach
  })
}

export type NativeRootWrapper = ComponentType<{ children: ReactNode }>

export function normalizeRouteModules(routes: RouteModules, routerRoot = 'app') {
  const prefix = projectRouteKey(routerRoot, '')
  const sources: RouteModules = {}
  for (const [file, load] of Object.entries(routes)) {
    sources[file.startsWith(prefix) ? './' + file.slice(prefix.length) : file] = load
  }
  return sources
}

export function createRouterRuntime(props: RootProps): AppRuntime {
  const routes = normalizeRouteModules(props.routes, props.routerRoot)
  return createManifestRuntime({
    ...props,
    routes,
    manifest: props.manifest ?? createRouteManifest(Object.keys(routes)),
  }).activate(Navigation)
}

export function Root({
  routes,
  manifest,
  routeModules,
  path,
  routerRoot,
  history,
  connect,
  serverContext,
  isClient,
  fallback,
  loaderTransport,
  prepareRoute,
  runtime,
  scheduleNavigation = startTransition,
}: RootProps & {
  scheduleNavigation?: (update: () => void, immediate?: boolean) => void
}) {
  const app = useMemo(
    () =>
      runtime ??
      createRouterRuntime({
        routes,
        manifest,
        routeModules,
        path,
        routerRoot,
        history,
        serverContext,
        isClient,
        loaderTransport,
        prepareRoute,
      }),
    [
      runtime,
      routes,
      manifest,
      routeModules,
      path,
      routerRoot,
      history,
      serverContext,
      isClient,
      loaderTransport,
      prepareRoute,
    ],
  )
  return (
    <RouterRoot
      app={app}
      connect={connect}
      isClient={isClient}
      serverContext={serverContext}
      fallback={fallback}
      scheduleNavigation={scheduleNavigation}
    />
  )
}

export function Slot() {
  const scope = useRouteScope()
  const app = useContext(AppContext)
  const nestedTabStack = useContext(NestedTabStackContext)
  if (!scope) return null
  // keyed by route, so the next route mounts a view of its own with its own boundary
  const outlet = (
    <RouteView
      key={scope.chain[scope.depth + 1]?.file}
      {...scope}
      depth={scope.depth + 1}
    />
  )
  if (
    nestedTabStack?.wrapSlot &&
    scope.depth === nestedTabStack.tabDepth &&
    scope.chain[scope.depth]?.file === nestedTabStack.tabLayoutFile &&
    scope.depth + 1 === scope.chain.length - 1
  ) {
    return nestedTabStack.wrapSlot(outlet, scope)
  }
  if (scope.depth === 0 && app?.hydrateLayoutFirst && scope.chain.length > 1) {
    app.onLayoutBoundary?.()
    return <Suspense fallback={null}>{outlet}</Suspense>
  }
  return outlet
}

export function NamedSlot({
  name,
  layoutContextKey,
  children,
}: {
  name: string
  layoutContextKey?: string
  children?: ReactNode
}) {
  const scope = useRouteScope()
  const state = useNavigationState()
  const entry = state.entries[state.index]
  const active = entry.intercept
  const owner = scope?.chain[scope.depth]?.file
  const route = entry.location.match?.route
  const screen = useMemo(() => entryScreen(entry), [entry])
  if (
    !scope ||
    !active ||
    !route ||
    active.slot !== name ||
    active.background.key !== scope.entry.key ||
    active.owner !== owner ||
    (layoutContextKey &&
      layoutContextKey !== owner &&
      !layoutContextKey.endsWith(owner.slice(1)))
  )
    return children
  return (
    <RouteView
      key={entry.key}
      entry={entry}
      chain={singleRouteChain(route)}
      depth={0}
      screen={screen}
    />
  )
}

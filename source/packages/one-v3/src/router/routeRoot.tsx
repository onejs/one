import {
  createContext,
  memo,
  startTransition,
  Suspense,
  useContext,
  useLayoutEffect,
  useMemo,
  useState,
  useSyncExternalStore,
} from 'react'
import { LoaderStore, type LoaderTransport } from './loaderStore'
import { NavigationSession, sessionKey } from './navigationSession'
import { RouteModuleCache, routeName, type RouteModules } from './routeModules'
import {
  AppContext,
  ScopeContext,
  ScreenContext,
  useRenderRuntime,
  type RouteScope,
  type ScreenInfo,
} from './routeRenderContext'
import {
  SplitPathnameContext,
  SplitRouteContext,
  type SplitRouteBinding,
} from './splitScope'
import { routeChain, singleRouteChain } from './stackState'
import type { Entry, HistoryEntry, Navigation, Location } from './navigation'
import type { RouteManifest } from '@one/route-manifest'
import type { InitialRouteData } from '@one/route-manifest/loaders'
import type { ComponentType, ReactNode } from 'react'

export interface AppRuntime {
  loaders: LoaderStore
  navigation: Navigation
  modules: RouteModuleCache
  manifest: RouteManifest
  hydrateLayoutFirst: boolean
  onLayoutBoundary?: () => void
  preload(location: Location, mode?: 'prefetch' | 'code'): Promise<string | undefined>
  refetch(location: Location): Promise<void>
}

type RenderRuntime = Omit<AppRuntime, 'navigation'> & {
  session: NavigationSession
  load(): Promise<AppRuntime>
  activate(Controller: typeof Navigation): AppRuntime
}
export type Runtime = AppRuntime | RenderRuntime

export function sessionFor(app: Runtime) {
  return 'navigation' in app ? app.navigation[sessionKey] : app.session
}

export async function loadRuntime(app: Runtime) {
  if ('navigation' in app) return app
  return app.load()
}

export type NavigationSnapshot = ReturnType<Navigation['getSnapshot']>
export const NavigationStateContext = createContext<NavigationSnapshot | null>(null)
export const ActiveLocationContext = createContext<Location | null>(null)
const FocusContext = createContext(true)
export const subscribeToShell = () => () => {}
export let activeRuntime: Runtime | undefined
const mountedRuntimes: Runtime[] = []
let detachActiveRuntime: (() => void) | undefined
const routerStoreListeners = new Set<() => void>()

function notifyRouterStore() {
  for (const listener of routerStoreListeners) listener()
}

function syncActiveRuntime() {
  const next = mountedRuntimes[0]
  if (activeRuntime === next) return
  detachActiveRuntime?.()
  detachActiveRuntime = undefined
  activeRuntime = next
  if (process.env.VXRN_PLATFORM === 'ios') {
    Object.assign(globalThis, {
      __oneStageNativeCard: next
        ? sessionFor(next).active?.stageCard.bind(sessionFor(next).active)
        : undefined,
    })
  }
  if (next) detachActiveRuntime = sessionFor(next).subscribe(notifyRouterStore)
  notifyRouterStore()
}

export function subscribeToStore(listener: () => void) {
  routerStoreListeners.add(listener)
  return () => {
    routerStoreListeners.delete(listener)
  }
}

export async function refetchLoader(href: string): Promise<void> {
  const app = activeRuntime
  if (!app) return
  const location = sessionFor(app).resolve(href)
  if (!location) return
  await app.refetch(location)
  const { error } = app.loaders.snapshot(location)
  if (error) throw error
}

export function useNavigationState() {
  const app = useRenderRuntime()
  return useContext(NavigationStateContext) ?? sessionFor(app).getSnapshot()
}

export function useActiveLocation() {
  const app = useRenderRuntime()
  return useContext(ActiveLocationContext) ?? sessionFor(app).entry().location
}

export function useIsFocused() {
  return useContext(FocusContext)
}

export interface RootProps {
  routes: RouteModules
  manifest?: RouteManifest
  routeModules?: RouteModuleCache
  path?: string
  routerRoot?: string
  history?: HistoryEntry
  connect?: (navigation: Navigation) => () => void
  serverContext?: InitialRouteData
  isClient?: boolean
  fallback?: ReactNode
  loaderTransport?: LoaderTransport
  prepareRoute?: (location: Location, park?: boolean) => Promise<unknown> | undefined
  runtime?: AppRuntime
}

export function createManifestRuntime(
  {
    routes,
    manifest,
    routeModules,
    path = '/',
    history,
    serverContext,
    loaderTransport,
    prepareRoute,
    isClient,
  }: RootProps & { manifest: RouteManifest },
  load: <T>(read: () => Promise<T>) => Promise<T> = (read) => read(),
): RenderRuntime {
  const modules = routeModules ?? new RouteModuleCache(routes)
  const loaders = new LoaderStore(modules, loaderTransport)
  async function preload(location: Location, mode?: 'prefetch' | 'code') {
    if (mode === 'code') {
      const route = location.match?.route
      if (route)
        await Promise.all([modules.preload(route, true), prepareRoute?.(location, true)])
      return
    }
    const [redirect] = await Promise.all([
      loaders.prepare(location, false, 'prefetch'),
      prepareRoute?.(location, mode === 'prefetch'),
    ])
    return redirect
  }
  const session = new NavigationSession(manifest, path, history, serverContext)
  const retainHistory = () => loaders.retainHistory(session.getSnapshot().entries)
  session.subscribe(retainHistory)
  retainHistory()
  if (serverContext) loaders.seed(session.entry().location, serverContext)
  let active: AppRuntime | undefined
  const runtime: RenderRuntime = {
    session,
    async load() {
      return (
        active ?? runtime.activate((await load(() => import('./navigation'))).Navigation)
      )
    },
    activate(Controller) {
      if (active) return active
      let releasePending: (() => void) | undefined
      const navigation = new Controller(
        manifest,
        path,
        history,
        (location) => {
          const styles = prepareRoute?.(location)
          // a route whose data and styles are in hand commits in the event that chose it
          if (!styles && loaders.hasNoLoaderSync(location)) return undefined
          const release = loaders.retain(location)
          releasePending?.()
          releasePending = release
          return Promise.all([loaders.prepare(location), styles]).then(
            ([redirect]) => redirect,
          )
        },
        modules,
        serverContext,
        session,
      )
      navigation.onLoadState((state) => {
        if (state === 'loaded') {
          releasePending?.()
          releasePending = undefined
        }
      })
      return (active = Object.assign(runtime, { navigation }))
    },
    modules,
    manifest,
    hydrateLayoutFirst:
      process.env.NODE_ENV === 'production' &&
      process.env.ONE_PLATFORM === 'web' &&
      (serverContext?.mode === 'ssr' || serverContext?.mode === 'ssg'),
    loaders,
    preload,
    async refetch(location) {
      const revision = session.active ? session.active.settledRevision() : 0
      const redirect = await loaders.prepare(location, true)
      if (redirect && revision !== undefined) {
        const navigation = session.active ?? (await runtime.load()).navigation
        if (
          navigation.settledRevision() === revision &&
          loaders.sameRequest(location, session.entry().location)
        ) {
          await navigation.replace(redirect)
        }
      }
    },
  }
  return runtime
}

// a change is a transition, so the current screen stays while the next one loads,
// unless its host committed it at once, as a tab bar selection
function scheduleTransition(update: () => void, immediate?: boolean) {
  if (immediate) update()
  else startTransition(update)
}

export function RouterRoot({
  app,
  connect,
  connectSession,
  isClient,
  serverContext,
  fallback,
  scheduleNavigation = scheduleTransition,
}: Pick<RootProps, 'connect' | 'isClient' | 'serverContext' | 'fallback'> & {
  app: Runtime
  connectSession?: (session: NavigationSession) => () => void
  scheduleNavigation?: (update: () => void, immediate?: boolean) => void
}) {
  const session = sessionFor(app)
  const shell = useSyncExternalStore(
    subscribeToShell,
    () => false,
    () => serverContext?.mode === 'spa-shell',
  )
  const [committedNav, setCommittedNav] = useState<{
    navigation: NavigationSession
    state: NavigationSnapshot
  }>(() => ({ navigation: session, state: session.getSnapshot() }))
  const navState =
    committedNav.navigation === session ? committedNav.state : session.getSnapshot()

  useLayoutEffect(() => {
    const syncNavigation = () => {
      const next = session.getSnapshot()
      const immediate = session.consumeImmediatePublish()
      scheduleNavigation(() => {
        setCommittedNav((current) =>
          current.navigation === session && current.state === next
            ? current
            : { navigation: session, state: next },
        )
      }, immediate)
    }
    const unsubscribeNav = session.subscribe(syncNavigation)
    if (
      committedNav.navigation !== session ||
      committedNav.state !== session.getSnapshot()
    )
      syncNavigation()
    if (!isClient) return unsubscribeNav
    mountedRuntimes.push(app)
    syncActiveRuntime()
    const disconnect =
      connectSession?.(session) ?? (session.active && connect?.(session.active))
    return () => {
      unsubscribeNav()
      session.active?.cancelPending()
      disconnect?.()
      const index = mountedRuntimes.indexOf(app)
      if (index !== -1) mountedRuntimes.splice(index, 1)
      syncActiveRuntime()
    }
  }, [app, connect, connectSession, isClient, scheduleNavigation, session])

  const activeLocation = navState.entries[navState.index].location
  return (
    <AppContext value={app}>
      <NavigationStateContext value={navState}>
        <ActiveLocationContext value={activeLocation}>
          <RootContent fallback={fallback} shell={shell} />
        </ActiveLocationContext>
      </NavigationStateContext>
    </AppContext>
  )
}

const RootContent = memo(function RootContent({
  fallback,
  shell,
}: {
  fallback?: ReactNode
  shell: boolean
}) {
  const { manifest } = useRenderRuntime()
  const state = useNavigationState()
  const selected = state.entries[state.index]
  const entry = selected.intercept?.background ?? selected
  const route = entry.location.match?.route
  // the root route is the screen of everything no navigator shows
  const screen = useMemo(() => entryScreen(entry), [entry])
  if (route) {
    const chain = shell ? route.layouts : routeChain(route)
    return <RouteView entry={entry} chain={chain} depth={0} screen={screen} />
  }
  const layout = manifest.layouts.find((route) => route.pattern === '/')
  return layout ? (
    <RouteView entry={entry} chain={singleRouteChain(layout)} depth={0} screen={screen} />
  ) : (
    fallback
  )
})

const rootScreenOptions = {}

// the screen of a route no navigator shows: the root route, or one a named slot intercepts
export function entryScreen(entry: Entry): ScreenInfo {
  const route = entry.location.match?.route
  return {
    key: String(entry.key),
    name: route ? routeName(route.file) : '',
    href: entry.location.href,
    params: entry.location.params,
    isFocused: true,
    options: rootScreenOptions,
  }
}

// set once the first route's leaf commits, after any hydration it went through
let firstRouteCommitted = false

export const RouteView = memo(function RouteView({
  entry,
  chain,
  depth,
  screenKey,
  paramDefaults,
  focused,
  splitColumn,
  screen: screenInfo,
  children,
}: RouteViewProps) {
  const parentFocused = useIsFocused()
  const app = useRenderRuntime()
  const { modules } = app
  const scope = useMemo(
    () => ({ entry, chain, depth, screenKey, paramDefaults }),
    [entry, chain, depth, screenKey, paramDefaults],
  )
  const route = chain[depth]
  const View = route && modules.view(route.file)
  const content = useMemo(() => children ?? (View && <View />), [children, View])
  const leaf = !!route && route === entry.location.match?.route && children === undefined
  const active = focused ?? parentFocused
  // a route view that mounts after the first route committed (a pushed screen, a tab's
  // first visit, a slot's next route) is its own suspense boundary, so a route committed
  // before its content is ready suspends alone, as a native push shows its own empty
  // screen. the first route has none, as server html carries no boundary to hydrate.
  const [bounded] = useState(() => firstRouteCommitted)
  if (!route) return null
  const screen = (
    <>
      {splitColumn ? (
        <SplitRouteContext value={splitColumn}>
          {splitColumn.detail ? (
            <SplitPathnameContext value={undefined}>{content}</SplitPathnameContext>
          ) : (
            content
          )}
        </SplitRouteContext>
      ) : (
        content
      )}
      {leaf && active && <RouteCommit entry={entry} navigation={sessionFor(app)} />}
    </>
  )
  const Fallback = bounded ? modules.suspenseFallback(chain, depth) : undefined
  const view = (
    <ScopeContext value={scope}>
      <FocusContext value={active}>
        {bounded ? (
          <Suspense
            fallback={
              Fallback && (
                <Fallback route={routeName(route.file)} params={entry.location.params} />
              )
            }
          >
            {screen}
          </Suspense>
        ) : (
          screen
        )}
      </FocusContext>
    </ScopeContext>
  )
  return screenInfo ? <ScreenContext value={screenInfo}>{view}</ScreenContext> : view
})

function RouteCommit({
  entry,
  navigation,
}: {
  entry: Entry
  navigation: NavigationSession
}) {
  const state = useContext(NavigationStateContext) ?? navigation.getSnapshot()
  // an intercepted route can cover a leaf without changing its navigator focus.
  const selected = state.entries[state.index] === entry
  useLayoutEffect(() => {
    firstRouteCommitted = true
    if (selected) navigation.commit(entry)
  }, [selected, navigation, entry])
  return null
}

export type RouteViewProps = RouteScope & {
  focused?: boolean
  children?: ReactNode
  splitColumn?: SplitRouteBinding
  screen?: ScreenInfo
}

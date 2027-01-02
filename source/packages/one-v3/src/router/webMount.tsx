import { loaderRequestPath } from '@one/route-manifest/loaders'
import { startTransition, useLayoutEffect } from 'react'
import { currentHref, historyEntry } from './browserHistory'
import { resolveClientLoader } from './clientLoaderResolver'
import { connectLinkPrefetch } from './linkPrefetch'
import { isSafeNavigationUrl } from './navigationLocation'
import {
  createManifestRuntime,
  loadRuntime,
  sessionFor,
  refetchLoader,
  type AppRuntime,
  RouterRoot,
  type RootProps,
} from './routeRoot'
import { SafeAreaProvider, initialSPAViewportMetrics } from './safeAreaWeb'
import { TabsHostContext } from './tabsHostContext'
import { activeWarmState } from './warmSession'
import { withBasePath, withoutBasePath } from './webBasePath'
import { webDeployment } from './webDeployment'
import type { CommandTable } from '../commands/definitions'
import type { RunNavigation } from './browserHistory'
import type { seedInitialBackStack } from './initialRoute'
import type { LoaderTransport } from './loaderStore'
import type { Location } from './navigation'
import type { NavigationSession } from './navigationSession'
import type { WebAppFlags } from '@one/bundler/project-options'
import type { ReactNode } from 'react'
import type { Root as ReactRoot } from 'react-dom/client'

export interface CreateAppProps extends Pick<
  RootProps,
  'routes' | 'manifest' | 'routerRoot'
> {
  cacheKey?: string
  flags?: WebAppFlags
  development?: boolean
  commands?: () => Promise<{ default: CommandTable }>
  getSetupPromise?: () => Promise<unknown>
  loadRouteStyles?: (file: string, park?: boolean) => Promise<unknown> | undefined
}

let detachCommands: (() => void) | undefined
let latestCommandsMount: object | undefined

function DocumentCommit({
  children,
  onCommit,
}: {
  children: ReactNode
  onCommit?: () => void
}) {
  useLayoutEffect(() => {
    onCommit?.()
  }, [onCommit])
  return children
}

type ManifestAppProps = CreateAppProps & {
  manifest: NonNullable<CreateAppProps['manifest']>
  seedBackStack?: typeof seedInitialBackStack
}

export function mountManifestApp(
  options: ManifestAppProps,
  headless?: { path?: string },
) {
  return mount(options, headless, createManifestRuntime, options.seedBackStack)
}

export async function mount<P extends CreateAppProps>(
  options: P,
  headless: { path?: string } | undefined,
  createRuntime: (
    props: P & RootProps,
    load: <T>(read: () => Promise<T>) => Promise<T>,
  ) => ReturnType<typeof createManifestRuntime> | AppRuntime,
  seedBackStack: typeof seedInitialBackStack | undefined,
) {
  const {
    cacheKey = '0',
    development = process.env.NODE_ENV === 'development',
    flags,
    getSetupPromise,
    loadRouteStyles,
    commands,
  } = options
  if (!headless) {
    detachCommands?.()
    detachCommands = undefined
  }
  const commandsMount = headless ? undefined : (latestCommandsMount = {})
  await getSetupPromise?.()
  const data = headless ? undefined : globalThis.__one_server_context__
  const spa = !data || data.mode === 'spa'
  const path = headless?.path ?? currentHref()
  const warm = activeWarmState.current
  warm?.hydrate({ flags })
  const saved = spa && path === '/' ? warm?.readWeb() : undefined
  const history = headless || saved ? undefined : historyEntry(window.history.state)
  const deployment = webDeployment(
    cacheKey,
    headless || development ? 'false' : process.env.ONE_SKEW_PROTECTION,
  )
  function prepareRoute(location: Location, park = false) {
    if (!park) deployment.prepare(location.href)
    const route = location.match?.route
    const files = route ? [...route.layouts.map(({ file }) => file), route.file] : []
    if (park) {
      for (const file of files) loadRouteStyles?.(file, true)
      return
    }
    const styles = () => Promise.all(files.map((file) => loadRouteStyles?.(file)))
    return files.some((file) => loadRouteStyles?.(file))
      ? deployment.load(styles)
      : undefined
  }
  const loaderTransport: LoaderTransport = async (location, refetch, prefetch) => {
    const request = loaderRequestPath({
      pathname: location.pathname,
      search: location.match?.route.mode === 'ssr' ? location.search : undefined,
      cacheKey,
      development,
      refetch,
    })
    const loaderUrl =
      typeof window !== 'undefined' &&
      window.location?.origin &&
      window.location.origin !== 'null'
        ? new URL(withBasePath(request), window.location.origin).href
        : withBasePath(request)
    const module: { loader?: () => unknown } = await deployment.load(
      () => import(loaderUrl),
      () => prefetch === true,
    )
    if (!module.loader) throw new Error(`Missing loader export in ${request}`)
    return module.loader()
  }
  const runtime = createRuntime(
    {
      ...options,
      routes: Object.fromEntries(
        Object.entries(options.routes).map(([file, load]) => [
          file,
          (prefetch?: () => boolean) => deployment.load(load, prefetch),
        ]),
      ),
      path: saved?.path ?? path,
      isClient: true,
      history: history?.unmaskOnReload ? { ...history, href: path } : history,
      serverContext: data,
      loaderTransport,
      prepareRoute,
    },
    deployment.load,
  )
  const session = sessionFor(runtime)
  if (warm && saved) {
    const warmRuntime = await loadRuntime(runtime)
    const restored = await warm.prepareRestoredRoute(warmRuntime, saved.path)
    if (restored !== saved.path) await warmRuntime.navigation.replace(restored)
    else warmRuntime.navigation.markRestoredLaunch()
  }
  const location = session.entry().location
  const route = location.match?.route
  const rootLayout = runtime.manifest.layouts.find((route) => route.pattern === '/')
  const documentFile = headless ? undefined : runtime.manifest.document
  const documentReady = documentFile && runtime.modules.loadDocument(documentFile)
  const renderReady = prepareWebRender(spa, deployment.load)
  async function prepareInitialRoute() {
    const loaderReady = runtime.loaders.prepare(location, false, 'initial')
    const stylesReady = prepareRoute(location)
    const routesReady = route
      ? runtime.modules.preload(route)
      : rootLayout && runtime.modules.load(rootLayout.file)
    const [redirect] = await Promise.all([loaderReady, stylesReady, routesReady])
    if (redirect) {
      const target = withBasePath(redirect)
      if (isSafeNavigationUrl(target)) window.location.replace(target)
      return
    }
    if (seedBackStack) await seedBackStack(runtime, prepareRoute)
    await resolveClientLoader(data)
    return true
  }
  if (spa && documentReady) {
    const [Document, render] = await Promise.all([documentReady, renderReady])
    await new Promise<void>((onCommit) => {
      render(
        <DocumentCommit onCommit={onCommit}>
          <Document />
        </DocumentCommit>,
      )
    })
  }
  const [ready, Document, render] = await Promise.all([
    prepareInitialRoute(),
    documentReady,
    renderReady,
  ])
  if (!ready) return
  const connect = (session: NavigationSession) => {
    let latest = 0
    const run: RunNavigation = (action) => {
      const intent = ++latest
      if (session.active) return action(session.active)
      return loadRuntime(runtime).then(({ navigation }) => {
        if (intent === latest && navigation.settledRevision() === 0)
          return action(navigation)
      })
    }
    const disconnect = deployment.connect(session, run, runtime.loaders)
    // the server document holds a Link clicked before its part of the page hydrates
    // (serverDocument.tsx); the router follows it, and any held before now
    const follow = (anchor: HTMLAnchorElement) => {
      if (!isSafeNavigationUrl(anchor.href)) return
      const url = new URL(anchor.href, window.location.href)
      const visible = withoutBasePath(url.pathname) + url.search + url.hash
      const masked = anchor.dataset.oneLink
      const path = masked ? withoutBasePath(masked) : visible
      if (!isSafeNavigationUrl(path)) return
      if (url.origin === window.location.origin && session.resolve(path)) {
        const options = masked ? { mask: { href: visible } } : undefined
        void run((navigation) => navigation.navigate(path, options)).catch(console.error)
      } else if (url.protocol === 'http:' || url.protocol === 'https:')
        window.location.assign(url)
    }
    Reflect.set(globalThis, '__oneFollowLink', follow)
    const pending: unknown = Reflect.get(globalThis, '__onePendingLink')
    Reflect.deleteProperty(globalThis, '__onePendingLink')
    if (pending instanceof HTMLAnchorElement) follow(pending)
    const stopWarmState = activeWarmState.current?.connectWeb(session)
    const stopValidation = session.subscribeValidation(() => {
      const { status, error, lastValidatedHref } = session.getValidationState()
      if (status !== 'error' || !error) return
      window.dispatchEvent(
        new CustomEvent('one-validation-error', {
          detail: {
            error: { message: error.message, name: error.name, stack: error.stack },
            href: lastValidatedHref,
            timestamp: Date.now(),
          },
        }),
      )
    })
    if (development) Object.assign(window, { __oneRefetchLoader: refetchLoader })
    const stopPrefetch = connectLinkPrefetch(
      session,
      runtime,
      development ? 'hover' : process.env.ONE_LINK_PREFETCH,
    )
    return () => {
      latest++
      if (Reflect.get(globalThis, '__oneFollowLink') === follow)
        Reflect.deleteProperty(globalThis, '__oneFollowLink')
      stopPrefetch()
      stopValidation()
      stopWarmState?.()
      disconnect()
      if (development) Object.assign(window, { __oneRefetchLoader: undefined })
    }
  }
  const content = (
    <SafeAreaProvider
      initialMetrics={spa && !headless ? initialSPAViewportMetrics() : undefined}
    >
      <TabsHostContext value={null}>
        <RouterRoot
          app={runtime}
          serverContext={data}
          connectSession={connect}
          isClient
        />
      </TabsHostContext>
    </SafeAreaProvider>
  )
  render(
    <DocumentCommit onCommit={headless ? undefined : hearClicks}>
      {Document ? <Document>{content}</Document> : content}
    </DocumentCommit>,
  )
  // commands bind shortcuts and menu state only, so the app's command module and
  // everything it imports load after the first route instead of ahead of it
  if (!headless && commands)
    void Promise.all([deployment.load(commands), import('../commands/webCommands')]).then(
      ([{ default: table }, { installWebCommands }]) => {
        if (latestCommandsMount === commandsMount)
          detachCommands = installWebCommands(table)
      },
      console.error,
    )
}

let root: ReactRoot | undefined
let commitRoot: (() => void) | undefined

// the first idle lets react try the latest click held by earlyLinkTaps.
function settle() {
  Reflect.set(globalThis, '__oneHydrated', true)
  const held: unknown = Reflect.get(globalThis, '__onePendingClick')
  if (held instanceof MouseEvent) replayClick(held)
}

function hearClicks() {
  commitRoot?.()
  if ('requestIdleCallback' in window) requestIdleCallback(settle)
  else setTimeout(settle, 200)
}

// the browser can go idle before a server suspense boundary hydrates. react
// stops a click there in root capture, before it has attached the target's
// props. a stop from an app's own capture handler must never replay.
function holdClick(event: MouseEvent) {
  const target = event.target
  if (!(target instanceof Element)) return
  const ready = () => Object.keys(target).some((key) => key.startsWith('__reactProps$'))
  if (ready()) return
  event.preventDefault()
  Reflect.set(globalThis, '__onePendingClick', event)
  if (!Reflect.get(globalThis, '__oneHydrated')) return
  // check only the blocked target. sending clicks to check would also
  // trigger document listeners and native actions like toggling a popover.
  const page = location.href
  const expires = performance.now() + 10_000
  let delay = 16
  const check = () => {
    if (Reflect.get(globalThis, '__onePendingClick') !== event) return
    if (location.href !== page || performance.now() >= expires) {
      Reflect.deleteProperty(globalThis, '__onePendingClick')
      return
    }
    if (!target.isConnected || ready()) return replayClick(event)
    delay = Math.min(delay * 2, 1000)
    setTimeout(check, delay)
  }
  setTimeout(check, delay)
}

// a held click goes to its element, or, when hydration replaced that element, to
// whatever a tap at the same point reaches now
function replayClick(held: MouseEvent) {
  Reflect.deleteProperty(globalThis, '__onePendingClick')
  const { target } = held
  const element =
    target instanceof Element && target.isConnected
      ? target
      : held.detail
        ? document.elementFromPoint(held.clientX, held.clientY)
        : null
  if (!element) return
  const click = new MouseEvent('click', held)
  Reflect.set(globalThis, '__onePendingClick', click)
  element.dispatchEvent(click)
}

function hasServerSuspense(container: Element) {
  const comments = container.ownerDocument.createNodeIterator(
    container,
    NodeFilter.SHOW_COMMENT,
  )
  for (let node = comments.nextNode(); node; node = comments.nextNode()) {
    if (node.nodeValue && /^\$(?:[!?~])?$/.test(node.nodeValue)) return true
  }
  return false
}

function webRender(
  create: () => ReactRoot,
  hydrate?: {
    container: Element | Document
    render: (element: ReactNode) => ReactRoot
    // one's runtime hears no event until it commits
    hearsAtCommit?: boolean
  },
) {
  return (element: ReactNode) => {
    if (!root && hydrate) {
      // a transition hydrates in slices that yield to the browser; a discrete
      // event on the unhydrated page still hydrates synchronously first
      // from ready on the root hears clicks on its container (earlyLinkTaps.ts holds earlier ones)
      const ready = () => {
        commitRoot = undefined
        Reflect.set(globalThis, '__oneHoldClick', holdClick)
        Reflect.set(globalThis, '__oneRootReady', hydrate.container)
      }
      if (hydrate.hearsAtCommit) commitRoot = ready
      startTransition(() => {
        root = hydrate.render(element)
      })
      if (!hydrate.hearsAtCommit) ready()
      return
    }
    startTransition(() => {
      root ??= create()
      root.render(element)
    })
  }
}

function prepareWebRender(
  spa: boolean,
  load: <T>(read: () => Promise<T>) => Promise<T> = (read) => read(),
) {
  const container = spa ? null : document.getElementById('__one-root')
  if (
    process.env.ONE_REACT_RUNTIME === 'one' &&
    (spa || (container && !hasServerSuspense(container)))
  ) {
    return load(() => import('../react-runtime/browser')).then(
      ({ createOneDOMRoot, hydrateOneDOMRoot }) =>
        webRender(
          () => createOneDOMRoot(document),
          container
            ? {
                container,
                hearsAtCommit: true,
                render: (element) => hydrateOneDOMRoot(container, element),
              }
            : undefined,
        ),
    )
  }
  const hydrateIn = container ?? document
  return load(() => import('react-dom/client')).then(({ createRoot, hydrateRoot }) =>
    webRender(
      () => createRoot(document),
      spa
        ? undefined
        : { container: hydrateIn, render: (element) => hydrateRoot(hydrateIn, element) },
    ),
  )
}

export function render(element: ReactNode) {
  if (typeof document === 'undefined') return
  const committed = <DocumentCommit onCommit={hearClicks}>{element}</DocumentCommit>
  if (root) {
    const mounted = root
    startTransition(() => mounted.render(committed))
    return
  }
  const data = globalThis.__one_server_context__
  void prepareWebRender(!data || data.mode === 'spa').then((ready) => ready(committed))
}

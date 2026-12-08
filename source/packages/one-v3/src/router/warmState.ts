import { createRouteManifest, type RouteManifest } from '@one/route-manifest'
import { matchRoute } from '@one/route-manifest/match'
import { rootNavigationState } from './navigationState'
import { matchRoutePattern, normalizeHref, normalizeRoutePattern } from './routeUtilities'
import {
  activeWarmState,
  browserStorage,
  forgetSavedState,
  storageKey,
} from './warmSession'
import type { NavigationSession } from './navigationSession'
import type { AppRuntime } from './routeContext'
import type {
  WarmNavigationSnapshot,
  WarmRouteSnapshot,
  WarmStartOptions,
  WebAppFlags,
} from '@one/bundler/project-options'
const launchKey = storageKey + 'restoring'
const maxAge = 7 * 24 * 60 * 60 * 1000

export interface WarmStateStorage {
  getItem(key: string): string | null
  setItem(key: string, value: string): void
  removeItem(key: string): void
}

export interface WarmStateEnvelope {
  v: 1
  schemaVersion: number
  updatedAt: number
  pathname?: string
  state?: WarmNavigationSnapshot
  sources: Record<string, unknown>
}

export interface WarmStateSource<T = unknown> {
  getSnapshot(): T
  hydrate(value: T): void
  validate?(value: unknown): value is T
}

type WarmConfig = WarmStartOptions & { storage?: WarmStateStorage; now?: () => number }
type WarmRouteImports = Record<string, () => Promise<unknown>>
type WarmInitialOptions = {
  routes?: WarmRouteImports
  flags?: WebAppFlags
  manifest?: RouteManifest
}

function record(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function decodeState(value: unknown, depth = 0): WarmNavigationSnapshot | undefined {
  if (
    depth >= 32 ||
    !record(value) ||
    !Array.isArray(value.routes) ||
    !value.routes.length
  )
    return
  const routes: WarmRouteSnapshot[] = []
  for (const route of value.routes) {
    if (!record(route) || typeof route.name !== 'string') return
    const state =
      route.state === undefined ? undefined : decodeState(route.state, depth + 1)
    if (route.state !== undefined && !state) return
    routes.push({
      name: route.name,
      path: typeof route.path === 'string' ? route.path : undefined,
      params: record(route.params) ? route.params : undefined,
      state,
    })
  }
  const index = value.index
  return {
    type: typeof value.type === 'string' ? value.type : undefined,
    routes,
    index:
      typeof index === 'number' &&
      Number.isInteger(index) &&
      index >= 0 &&
      index < routes.length
        ? index
        : undefined,
  }
}

function collectPaths(state: WarmNavigationSnapshot): string[] {
  return state.routes
    .slice(0, (state.index ?? state.routes.length - 1) + 1)
    .flatMap((route) => {
      const nested = route.state ? collectPaths(route.state) : []
      return nested.length ? nested : route.path ? [normalizeHref(route.path)] : []
    })
}

function jsonValue(value: unknown, parents = new Set<object>()): unknown {
  if (typeof value === 'number') return Number.isFinite(value) ? value : undefined
  if (value === null || typeof value === 'string' || typeof value === 'boolean')
    return value
  if (typeof value !== 'object' || parents.size >= 32 || parents.has(value)) return
  if (value instanceof Date)
    return Number.isFinite(value.getTime()) ? value.toISOString() : undefined
  parents.add(value)
  const result = Array.isArray(value)
    ? value.map((part) => jsonValue(part, parents) ?? null)
    : Object.fromEntries(
        Object.entries(value).map(([key, item]) => [key, jsonValue(item, parents)]),
      )
  parents.delete(value)
  return result
}

export function createWarmState(fallbackStorage?: WarmStateStorage, native = false) {
  return createPersistence(fallbackStorage, native, false)
}

function createPersistence(
  fallbackStorage: WarmStateStorage | undefined,
  native: boolean,
  errored: boolean,
) {
  let config: WarmConfig = fallbackStorage ? { enabled: true } : {}
  let restored: WarmStateEnvelope | null | undefined
  let restoredRoute: { path: string; history: string[] } | null | undefined
  let pending: WarmStateEnvelope | undefined
  let timer: ReturnType<typeof setTimeout> | undefined
  let preload: Promise<unknown> | undefined
  let preloadedPath: string | undefined
  let lastState: WarmNavigationSnapshot | undefined
  let lastPath: string | undefined
  const sources = new Map<string, { read(): unknown; apply(value: unknown): void }>()
  const hydrated = new Set<string>()

  function getStorage() {
    return config.storage ?? fallbackStorage ?? browserStorage()
  }

  function configure(options: WarmConfig) {
    config = { ...config, ...options }
  }

  function getHydrated() {
    if (!config.enabled) return null
    if (restored !== undefined) return restored
    const storage = getStorage()
    if (!storage) return null
    restored = null
    try {
      if (native && storage.getItem(launchKey)) {
        storage.removeItem(storageKey)
        storage.removeItem(launchKey)
        return null
      }
      const raw = storage.getItem(storageKey)
      if (!raw) return null
      let data: unknown
      try {
        data = JSON.parse(raw)
      } catch {
        storage.removeItem(storageKey)
        return null
      }
      const state =
        record(data) && data.state !== undefined ? decodeState(data.state) : undefined
      if (
        !record(data) ||
        data.v !== 1 ||
        data.schemaVersion !== (config.schemaVersion ?? 1) ||
        typeof data.updatedAt !== 'number' ||
        !Number.isFinite(data.updatedAt) ||
        (config.now ?? Date.now)() - data.updatedAt > (config.maxAgeMs ?? maxAge) ||
        (data.state !== undefined && !state) ||
        !record(data.sources)
      ) {
        storage.removeItem(storageKey)
        return null
      }
      if (native) storage.setItem(launchKey, '1')
      restored = {
        v: 1,
        schemaVersion: data.schemaVersion,
        updatedAt: data.updatedAt,
        pathname: typeof data.pathname === 'string' ? data.pathname : undefined,
        state,
        sources: data.sources,
      }
      return restored
    } catch {
      return null
    }
  }

  function restoreTarget() {
    if (restoredRoute !== undefined) return restoredRoute
    const envelope = getHydrated()
    if (!envelope) return
    restoredRoute = null
    let paths = envelope.state ? collectPaths(envelope.state) : []
    let path = paths.at(-1) ?? (envelope.pathname && normalizeHref(envelope.pathname))
    if (!path) return
    if (
      config.excludeRoutes?.some((pattern) => matchRoutePattern(pattern, path ?? '/')) ||
      (config.includeRoutes?.length &&
        !config.includeRoutes.some((pattern) => matchRoutePattern(pattern, path ?? '/')))
    )
      return
    if (envelope.state && config.alignRoute) {
      const aligned = config.alignRoute({ pathname: path, state: envelope.state })
      if (aligned === false || aligned === null) return
      if (typeof aligned === 'string') {
        path = normalizeHref(aligned)
        paths = []
      } else if (typeof aligned === 'object' && aligned.routes.length) {
        paths = collectPaths(aligned)
        const focused = aligned.routes[aligned.index ?? aligned.routes.length - 1]
        path =
          paths.at(-1) ??
          normalizeHref(focused?.name === 'index' ? '/' : (focused?.name ?? path))
      }
    }
    restoredRoute = { path, history: paths.slice(0, -1) }
    return restoredRoute
  }

  function register<T>(key: string, source: WarmStateSource<T>) {
    const receiver: WarmStateSource = source
    const entry = {
      read: () => receiver.getSnapshot(),
      apply(value: unknown) {
        if (hydrated.has(key)) return
        if (receiver.validate && !receiver.validate(value)) return
        receiver.hydrate(value)
        hydrated.add(key)
      },
    }
    sources.set(key, entry)
    if (config.enabled && restored && Object.hasOwn(restored.sources, key))
      entry.apply(restored.sources[key])
    return () => {
      if (sources.get(key) === entry) sources.delete(key)
    }
  }

  function hydrate({ routes, flags, manifest }: WarmInitialOptions = {}) {
    if (flags?.warmStart !== undefined) {
      const flag = flags.warmStart
      configure(
        typeof flag === 'boolean' ? { enabled: flag } : { enabled: true, ...flag },
      )
    }
    const envelope = getHydrated()
    if (!envelope) return null
    for (const [key, source] of sources) {
      if (Object.hasOwn(envelope.sources, key)) source.apply(envelope.sources[key])
    }
    const path = config.preloadRoutes !== false && routes && restoreTarget()?.path
    if (path && routes && path !== preloadedPath) {
      const { pages } = manifest ?? createRouteManifest(Object.keys(routes))
      const route = matchRoute(pages, normalizeRoutePattern(path))?.route
      if (route) {
        preloadedPath = path
        const current = Promise.all(
          [...route.layouts, route].map(({ file }) =>
            Promise.resolve().then(routes[file]),
          ),
        )
          .catch(() => undefined)
          .finally(() => {
            if (preload === current) preload = undefined
          })
        preload = current
      }
    }
    return envelope
  }

  function read() {
    return config.restoreRoute === false ? undefined : (restoreTarget() ?? undefined)
  }

  function readWeb() {
    return config.restoreWebRoute === true ? (restoreTarget() ?? undefined) : undefined
  }

  function settle() {
    if (!native || !restored || errored) return
    try {
      getStorage()?.removeItem(launchKey)
    } catch {
      return
    }
  }

  function markError() {
    errored = true
    clearTimeout(timer)
    timer = undefined
    pending = undefined
    forgetSavedState(getStorage())
  }

  function recover() {
    errored = false
  }

  function flush() {
    clearTimeout(timer)
    timer = undefined
    if (!pending || !config.enabled || errored) return false
    const storage = getStorage()
    if (!storage) return false
    try {
      storage.setItem(storageKey, JSON.stringify(pending))
      pending = undefined
      return true
    } catch {
      return false
    }
  }

  function schedule(navState?: unknown, pathname?: string) {
    if (!config.enabled || errored || !getStorage()) return
    if (navState !== undefined) lastState = decodeState(jsonValue(navState))
    if (pathname !== undefined) lastPath = normalizeHref(pathname)
    pending = {
      v: 1,
      schemaVersion: config.schemaVersion ?? 1,
      updatedAt: (config.now ?? Date.now)(),
      pathname: lastPath,
      state: lastState,
      sources: Object.fromEntries(
        [...sources].map(([key, source]) => [key, jsonValue(source.read())]),
      ),
    }
    clearTimeout(timer)
    timer = setTimeout(flush, 250)
  }

  function clear({ keepConfig }: { keepConfig?: boolean } = {}) {
    clearTimeout(timer)
    timer = undefined
    const storage = getStorage()
    restored = undefined
    restoredRoute = undefined
    pending = undefined
    preload = undefined
    preloadedPath = undefined
    lastState = undefined
    lastPath = undefined
    errored = false
    hydrated.clear()
    if (!keepConfig) {
      config = {}
      sources.clear()
    }
    try {
      storage?.removeItem(storageKey)
      storage?.removeItem(launchKey)
    } catch {
      return
    }
  }

  async function waitForPreload(timeoutMs = 200) {
    if (!preload) return
    if (timeoutMs <= 0) {
      await preload
      return
    }
    let timeout: ReturnType<typeof setTimeout> | undefined
    try {
      await Promise.race([
        preload,
        new Promise<void>((resolve) => {
          timeout = setTimeout(resolve, timeoutMs)
        }),
      ])
    } finally {
      clearTimeout(timeout)
    }
  }

  function bindNativeStorage(storage: WarmStateStorage | undefined) {
    native = true
    fallbackStorage = storage
    if (storage && config.enabled === undefined) configure({ enabled: true })
  }

  return {
    bindNativeStorage,
    clear,
    configure,
    enabled: () => config.enabled === true,
    flush,
    getHydrated,
    hydrate,
    hasPreload: () => preload !== undefined,
    isErrored: () => errored,
    markError,
    read,
    readWeb,
    recover,
    register,
    schedule,
    settle,
    waitForPreload,
  }
}

type WarmState = ReturnType<typeof createWarmState>

export function getWarmState() {
  if (activeWarmState.current) return activeWarmState.current
  const state = createPersistence(undefined, false, activeWarmState.failed)
  return (activeWarmState.current = Object.assign(state, {
    prepareRestoredRoute,
    connectWeb(navigation: NavigationSession) {
      if (!state.enabled()) return
      const save = () =>
        state.schedule(
          rootNavigationState(navigation.getSnapshot()),
          navigation.entry().location.href,
        )
      const stop = navigation.subscribe(save)
      save()
      window.addEventListener('pagehide', state.flush)
      return () => {
        stop()
        window.removeEventListener('pagehide', state.flush)
        state.flush()
      }
    },
  }))
}

export const clearWarmState: WarmState['clear'] = (...args) =>
  getWarmState().clear(...args)
export const configureWarmState: WarmState['configure'] = (...args) =>
  getWarmState().configure(...args)
export const flushWarmState: WarmState['flush'] = (...args) =>
  getWarmState().flush(...args)
export const getHydratedWarmState: WarmState['getHydrated'] = (...args) =>
  getWarmState().getHydrated(...args)
export const hydrateWarmInitialLoad: WarmState['hydrate'] = (...args) =>
  getWarmState().hydrate(...args)
export const isWarmRoutePreloadPending: WarmState['hasPreload'] = (...args) =>
  getWarmState().hasPreload(...args)
export const registerWarmStateSource: WarmState['register'] = (...args) =>
  getWarmState().register(...args)
export const scheduleWarmStatePersist: WarmState['schedule'] = (...args) =>
  getWarmState().schedule(...args)
export const waitForWarmRoutePreload: WarmState['waitForPreload'] = (...args) =>
  getWarmState().waitForPreload(...args)

export async function prepareRestoredRoute(runtime: AppRuntime, saved: string) {
  const { navigation, modules } = runtime
  const location = navigation.resolve(saved)
  const route = saved.startsWith('/') && location?.match?.route
  if (!route || !location || route.segments.at(-1)?.kind === 'notFound') return '/'
  for (const module of await modules.preload(route)) {
    if (module.restore === false) return '/'
    if (typeof module.restore !== 'function') continue
    const target = module.restore({
      pathname: location.pathname,
      params: location.params,
    })
    if (target === false || target === null) return '/'
    if (typeof target === 'string') {
      const redirected = target.startsWith('/') && navigation.resolve(target)
      return redirected &&
        redirected.match &&
        redirected.match.route.segments.at(-1)?.kind !== 'notFound'
        ? redirected.href
        : '/'
    }
  }
  return location.href
}

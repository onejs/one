import {
  readLoaderResult,
  toLoaderKey,
  type InitialRouteData,
  type LoaderMatch,
} from '@one/route-manifest/loaders'
import type { Entry, Location } from './navigation'
import type { RouteModuleCache } from './routeModules'

export type LoaderTransport = (
  location: Location,
  refetch?: number,
  prefetch?: boolean,
) => Promise<unknown>

export class LoaderResponseError extends Error {
  constructor(
    message: string,
    readonly routeId: string,
  ) {
    super(message)
  }
}

export interface LoaderTimingEntry {
  path: string
  startTime: number
  moduleLoadTime?: number
  executionTime?: number
  totalTime?: number
  error?: string
  source: 'prefetch' | 'preload' | 'initial' | 'refetch'
}

const timingHistory: LoaderTimingEntry[] = []

export function getLoaderTimingHistory(): LoaderTimingEntry[] {
  return timingHistory.slice()
}

function recordTiming(entry: LoaderTimingEntry) {
  entry.totalTime = performance.now() - entry.startTime
  timingHistory.unshift(entry)
  if (timingHistory.length > 50) timingHistory.pop()
  if (typeof window === 'undefined' || process.env.ONE_PLATFORM !== 'web') return
  window.dispatchEvent(new CustomEvent('one-loader-timing', { detail: entry }))
  if (entry.error) {
    window.dispatchEvent(
      new CustomEvent('one-error', {
        detail: {
          error: { message: entry.error, name: 'LoaderError' },
          route: { pathname: entry.path },
          timestamp: Date.now(),
          type: 'loader',
        },
      }),
    )
  }
}

interface LoaderState {
  matches: readonly LoaderMatch[]
  state: 'idle' | 'loading'
  error?: Error
  redirected?: true
}

const empty: LoaderState = { matches: [], state: 'idle' }
const redirected: LoaderState = { ...empty, redirected: true }
const coldLimit = 64
const ssrRequestKeys = new WeakMap<
  Location,
  { file: string; pathname: string; search: string; id: string }
>()

function key(location: Location) {
  const route = location.match?.route
  const pathname = location.pathname
  const file = route?.file ?? ''
  const search = route?.mode === 'ssr' ? location.search : ''
  if (!search) return `${file}:${pathname}`
  const cached = ssrRequestKeys.get(location)
  if (cached?.file === file && cached.pathname === pathname && cached.search === search)
    return cached.id
  const id = `${file}:${toLoaderKey(pathname, search)}`
  ssrRequestKeys.set(location, { file, pathname, search, id })
  return id
}

function matchingData(
  location: Location,
  pageData: unknown,
  previous?: readonly LoaderMatch[],
  layoutData?: Record<string, unknown>,
) {
  const match = location.match
  if (!match) return []
  return [...match.route.layouts, match.route].map((route) => ({
    routeId: route.file,
    pathname: location.pathname,
    params: match.params,
    loaderData:
      route === match.route
        ? pageData
        : layoutData
          ? layoutData[route.file]
          : previous?.find(({ routeId }) => routeId === route.file)?.loaderData,
  }))
}

export class LoaderStore {
  #results = new Map<string, LoaderState>()
  #cold = new Set<string>()
  #retained = new Map<string, number>()
  #history = new Map<string, () => void>()
  #historyEntries?: readonly Entry[]
  #requests = new Map<string, Promise<string | undefined>>()
  #prefetches = new WeakSet<Promise<string | undefined>>()
  // spa shells whose layouts the document rendered and whose page data is still loading
  #shells = new Set<string>()
  #listeners = new Set<() => void>()
  #refreshCount = 0

  readonly #modules: RouteModuleCache
  readonly #transport?: LoaderTransport

  constructor(modules: RouteModuleCache, transport?: LoaderTransport) {
    this.#modules = modules
    this.#transport = transport
  }

  retainHistory(entries: readonly Entry[]) {
    if (this.#historyEntries === entries) return
    this.#historyEntries = entries
    const next = new Map<string, () => void>()
    for (const entry of entries) {
      for (
        let route: Entry | undefined = entry;
        route;
        route = route.intercept?.background
      ) {
        const id = key(route.location)
        if (!next.has(id)) next.set(id, this.#history.get(id) ?? this.#retainKey(id))
      }
    }
    for (const [id, release] of this.#history) {
      if (!next.has(id)) release()
    }
    this.#history = next
  }

  retain(location: Location) {
    return this.#retainKey(key(location))
  }

  #retainKey(id: string) {
    this.#retained.set(id, (this.#retained.get(id) ?? 0) + 1)
    this.#cold.delete(id)
    return () => {
      const count = this.#retained.get(id)!
      if (count > 1) this.#retained.set(id, count - 1)
      else {
        this.#retained.delete(id)
        if (this.#results.has(id)) this.#touch(id)
      }
    }
  }

  #touch(id: string) {
    if (this.#retained.has(id)) return
    this.#cold.delete(id)
    this.#cold.add(id)
    if (this.#cold.size > coldLimit) {
      const oldest = this.#cold.values().next().value!
      this.#cold.delete(oldest)
      this.#results.delete(oldest)
    }
  }

  isPrepared(location: Location) {
    const id = key(location)
    const previous = this.#results.get(id)
    return this.#requests.has(id) || (previous?.state === 'idle' && !previous.error)
  }

  seed(location: Location, initial: InitialRouteData) {
    const matches = initial.matches
    const shell = initial.mode === 'spa-shell'
    const pageData = shell
      ? undefined
      : (matches?.at(-1)?.loaderData ?? initial.loaderData)
    const id = key(location)
    if (shell && this.#transport) this.#shells.add(id)
    this.#results.set(id, {
      matches: matchingData(location, pageData, matches),
      state: shell && this.#transport ? 'loading' : 'idle',
    })
    this.#touch(id)
  }

  snapshot(location: Location) {
    return this.#results.get(key(location)) ?? empty
  }

  sameRequest(left: Location, right: Location) {
    return key(left) === key(right)
  }

  subscribe = (listener: () => void) => {
    this.#listeners.add(listener)
    return () => {
      this.#listeners.delete(listener)
    }
  }

  hasNoLoaderSync(location: Location): boolean {
    const route = location.match?.route
    if (!route) return true
    const id = key(location)
    if (this.#requests.has(id)) return false
    const previous = this.#results.get(id)
    if (previous?.state === 'idle' && !previous.error && !previous.redirected) {
      this.#touch(id)
      return true
    }
    const modules = this.#modules.getPreloaded(route)
    if (!modules) return false
    return !this.#transport || !modules.some(({ loader }) => typeof loader === 'function')
  }

  async prepare(
    location: Location,
    refetch = false,
    source: LoaderTimingEntry['source'] = refetch ? 'refetch' : 'preload',
  ): Promise<string | undefined> {
    const route = location.match?.route
    if (!route) return
    const id = key(location)
    const pending = this.#requests.get(id)
    // a prefetch gives up quietly, so a navigation that joins one loads again if it fails
    if (pending) {
      if (source === 'prefetch' || !this.#prefetches.has(pending)) return pending
      void this.#modules.preload(route).catch(() => {})
      return pending.catch(() => this.prepare(location, refetch, source))
    }
    const previous = this.#results.get(id)
    if (
      previous?.state === 'idle' &&
      !previous.error &&
      !previous.redirected &&
      !refetch
    ) {
      this.#touch(id)
      return
    }

    const timing: LoaderTimingEntry | undefined =
      process.env.NODE_ENV === 'development'
        ? { path: location.pathname, startTime: performance.now(), source }
        : undefined
    const request = this.#load(
      location,
      refetch || Boolean(previous?.error || previous?.redirected),
      source === 'prefetch',
      timing,
    )
      .then((result) => {
        if (result.kind === 'redirect') {
          this.#publish(id, previous ?? redirected)
          return result.path
        }
        const error =
          result.kind === 'error'
            ? new LoaderResponseError(result.message, result.routeId ?? route.file)
            : undefined
        if (timing && error) timing.error = error.message
        // the shell's layouts hydrate from the document's data, so its first page load
        // keeps that data rather than a later run of the layout loaders
        const hydrating = this.#shells.delete(id)
        this.#publish(id, {
          matches: matchingData(
            location,
            result.kind === 'data' ? result.data : undefined,
            this.#results.get(id)?.matches ?? previous?.matches,
            hydrating ? undefined : result.layoutData,
          ),
          state: 'idle',
          error,
        })
      })
      .catch((error: unknown) => {
        const failure = error instanceof Error ? error : new Error(String(error))
        if (timing) timing.error = failure.message
        this.#publish(id, {
          matches: previous?.matches ?? [],
          state: 'idle',
          error: failure,
        })
        throw failure
      })
      .finally(() => {
        this.#requests.delete(id)
        if (timing && (timing.moduleLoadTime !== undefined || timing.error))
          recordTiming(timing)
      })
    this.#requests.set(id, request)
    if (source === 'prefetch') this.#prefetches.add(request)
    if (refetch) this.#publish(id, { matches: previous?.matches ?? [], state: 'loading' })
    return request
  }

  async #load(
    location: Location,
    refetch: boolean,
    prefetch: boolean,
    timing?: LoaderTimingEntry,
  ) {
    const route = location.match?.route
    if (!route) return readLoaderResult(undefined)
    const modules = await this.#modules.preload(route, prefetch)
    if (!this.#transport || !modules.some(({ loader }) => typeof loader === 'function'))
      return readLoaderResult(undefined)
    if (timing) timing.moduleLoadTime = performance.now() - timing.startTime
    const data = await this.#transport(
      location,
      refetch ? Date.now() + this.#refreshCount++ : undefined,
      prefetch,
    )
    return readLoaderResult(data)
  }

  #publish(id: string, next: LoaderState) {
    this.#results.set(id, next)
    this.#touch(id)
    for (const listener of this.#listeners) listener()
  }
}

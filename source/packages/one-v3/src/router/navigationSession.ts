import { external, getLocation, visiblePath } from './navigationLocation'
import type {
  Entry,
  HistoryEntry,
  Navigation,
  NavigationHost,
  NavigationState,
} from './navigation'
import type { ValidationState } from './validateParams'
import type { RouteManifest } from '@one/route-manifest'
import type { InitialRouteData } from '@one/route-manifest/loaders'

export const sessionKey = Symbol()

export function subscribe<T>(listeners: Set<T>, listener: T) {
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

export class NavigationSession {
  active?: Navigation
  state: NavigationState
  host?: NavigationHost
  immediate = false
  // restore the covered element after its entry commits again.
  readonly focusMemory = new Map<number, WeakRef<HTMLElement>>()
  #validation: ValidationState = { status: 'idle' }
  #validationListeners = new Set<() => void>()
  getValidationState = () => this.#validation
  subscribeValidation = (listener: () => void) =>
    subscribe(this.#validationListeners, listener)
  setValidation(state: ValidationState) {
    this.#validation = state
    for (const listener of this.#validationListeners) listener()
  }

  resolve(href: string, from = this.entry().location.href) {
    if (!external.test(href)) return getLocation(this.state.routes, href, from)
  }

  #listeners = new Set<() => void>()
  #commitListeners = new Set<(entry: Entry) => void>()
  #committedEntry?: Entry

  constructor(
    manifest: RouteManifest,
    href: string,
    readonly history?: HistoryEntry,
    initial?: Pick<InitialRouteData, 'mode' | 'matches'>,
  ) {
    const routes = manifest.pages.filter((route) => !route.slot)
    const key = history?.key ?? 0
    const initialHref = history?.href ?? href
    let location = getLocation(routes, initialHref)
    const page = initial?.matches?.at(-1)?.routeId
    // the server answered not found when it names another page, or sends a shell for an
    // SSG url, since every generated SSG page is served prerendered
    const ungenerated =
      (initial?.mode === 'spa' || initial?.mode === 'spa-shell') &&
      location.match?.route.mode === 'ssg'
    if (ungenerated || (page && page !== location.match?.route.file)) {
      const fallback = getLocation(
        routes.filter(
          (route) =>
            (ungenerated || route.file === page) &&
            route.segments.at(-1)?.kind === 'notFound',
        ),
        initialHref,
      )
      if (fallback.match) location = fallback
    }
    this.state = { routes, entries: [{ key, location }], index: 0 }
  }

  getSnapshot = () => this.state
  entry() {
    return this.state.entries[this.state.index]
  }
  subscribe = (listener: () => void) => subscribe(this.#listeners, listener)
  notify() {
    for (const listener of this.#listeners) listener()
  }
  consumeImmediatePublish() {
    const value = this.immediate
    this.immediate = false
    return value
  }

  attach(host: NavigationHost) {
    const { key, location } = this.entry()
    host.replace?.(
      this.history ?? {
        key,
        index: 0,
        href: location.href,
        visibleHref: visiblePath(location.href),
      },
    )
    this.host = host
    return () => {
      if (this.host !== host) return
      this.host = undefined
      this.active?.cancelPending()
    }
  }

  commit(entry: Entry) {
    if (entry !== this.entry()) return
    const changed = this.#committedEntry !== entry
    this.#committedEntry = entry
    this.host?.commit?.(entry)
    if (changed) {
      for (const listener of this.#commitListeners) listener(entry)
    }
    const remembered = this.focusMemory.get(entry.key)?.deref()
    this.focusMemory.delete(entry.key)
    if (remembered?.isConnected) remembered.focus({ preventScroll: true })
  }

  isCommitted(entry: Entry) {
    return this.#committedEntry === entry
  }

  /** @internal */
  subscribeToCommit(listener: (entry: Entry) => void) {
    this.#commitListeners.add(listener)
    if (this.#committedEntry) listener(this.#committedEntry)
    return () => {
      this.#commitListeners.delete(listener)
    }
  }
}

import { isSafeNavigationUrl } from './navigationLocation'
import { withBasePath, withoutBasePath } from './webBasePath'
import type { LoaderStore } from './loaderStore'
import type { HistoryEntry, Location, Navigation } from './navigation'
import type { NavigationSession } from './navigationSession'

export function currentHref() {
  return withoutBasePath(
    window.location.pathname + window.location.search + window.location.hash,
  )
}

export function historyEntry(value: unknown): HistoryEntry | undefined {
  if (typeof value !== 'object' || value === null || !('__one' in value)) return
  const state = value.__one
  if (
    typeof state !== 'object' ||
    state === null ||
    !('key' in state) ||
    typeof state.key !== 'number' ||
    !('index' in state) ||
    typeof state.index !== 'number' ||
    !('href' in state) ||
    typeof state.href !== 'string' ||
    !('visibleHref' in state) ||
    typeof state.visibleHref !== 'string'
  )
    return
  // replaceState can keep the router's state while changing the address.
  // a mask is valid only while the browser still shows its visible url.
  const href = currentHref()
  if (
    state.visibleHref !== href &&
    URL.parse(withBasePath(state.visibleHref), window.location.href)?.href !==
      window.location.href
  ) {
    return { key: state.key, index: state.index, href, visibleHref: href }
  }
  return {
    key: state.key,
    index: state.index,
    href: state.href,
    visibleHref: state.visibleHref,
    unmaskOnReload: 'unmaskOnReload' in state && state.unmaskOnReload === true,
    scroll:
      'scroll' in state && typeof state.scroll === 'boolean' ? state.scroll : undefined,
    scrollGroup:
      'scrollGroup' in state && typeof state.scrollGroup === 'string'
        ? state.scrollGroup
        : undefined,
  }
}

export type RunNavigation = (
  run: (navigation: Navigation) => Promise<void>,
) => Promise<void>
const MAX_SCROLL_POSITIONS = 256

function setBounded<K, V>(map: Map<K, V>, key: K, value: V, limit: number) {
  map.delete(key)
  map.set(key, value)
  while (map.size > limit) {
    const oldest = map.keys().next().value
    if (oldest === undefined) break
    map.delete(oldest)
  }
}

export function connectBrowserHistory(
  session: NavigationSession,
  run: RunNavigation,
  loaders: LoaderStore,
  isStale = () => false,
) {
  const positions = new Map<number, { x: number; y: number }>()
  const groups = new Map<string, { x: number; y: number }>()
  const retained = new Map<number, { location: Location; release: () => void }>()
  const restoration = window.history.scrollRestoration
  window.history.scrollRestoration = 'manual'
  let current: HistoryEntry | undefined
  let pending:
    | {
        href: string
        mode: 'initial' | 'navigate' | 'restore'
        entry?: HistoryEntry
        previousGroup?: string
      }
    | undefined
  let reversal: { key: number; resolve(restored: boolean): void } | undefined
  let stopHashWatch: (() => void) | undefined
  let confirmed: { key: number; resolve(): void } | undefined

  function retainCurrent() {
    const { key, location } = session.entry()
    if (!current || current.key !== key || current.href !== location.href) return
    const previous = retained.get(current.index)
    if (previous?.location === location) return
    const release = loaders.retain(location)
    previous?.release()
    retained.set(current.index, { location, release })
  }

  function remember() {
    const position = { x: window.scrollX, y: window.scrollY }
    const { key, location } = session.entry()
    const group = session.active?.scrollGroup(location.pathname)
    setBounded(positions, key, position, MAX_SCROLL_POSITIONS)
    if (current?.scrollGroup !== undefined)
      setBounded(groups, current.scrollGroup, position, MAX_SCROLL_POSITIONS)
    if (group !== undefined) setBounded(groups, group, position, MAX_SCROLL_POSITIONS)
    return group
  }

  const detach = session.attach({
    push(entry) {
      const href = withBasePath(entry.visibleHref)
      if (isStale()) return window.location.assign(href)
      const previousGroup = remember()
      window.history.pushState({ __one: entry }, '', href)
      for (const [index, saved] of retained) {
        if (index < entry.index) continue
        saved.release()
        retained.delete(index)
      }
      current = entry
      pending = { href: entry.href, mode: 'navigate', entry, previousGroup }
    },
    replace(entry) {
      const href = withBasePath(entry.visibleHref)
      if (isStale()) return window.location.replace(href)
      const mode = current ? 'navigate' : 'initial'
      const previousGroup = current && remember()
      window.history.replaceState({ ...window.history.state, __one: entry }, '', href)
      // replaceState keeps the forward entries, even when the router drops their views.
      if (current) {
        retained.get(current.index)?.release()
        retained.delete(current.index)
      }
      current = entry
      pending = { href: entry.href, mode, entry, previousGroup }
      retainCurrent()
    },
    go(delta, undo) {
      if (undo) {
        reversal = {
          key: session.entry().key,
          resolve(restored) {
            if (!restored) return
            current = historyEntry(window.history.state)
            pending = undefined
          },
        }
      }
      window.history.go(delta)
    },
    open(href) {
      if (!isSafeNavigationUrl(href)) return
      window.location.assign(href)
    },
    commit(entry) {
      if (pending?.href !== entry.location.href) return
      const request = pending
      pending = undefined
      stopHashWatch?.()
      const policy = session.active?.scrollPolicy()
      if (
        request.entry?.scroll === false ||
        (policy === true && request.mode !== 'initial')
      )
        return
      const restored =
        request.mode === 'restore' && policy !== 'restore' && positions.get(entry.key)
      if (restored) {
        window.scrollTo(restored.x, restored.y)
        return
      }
      const hash = entry.location.hash.slice(1)
      if (hash) {
        let id = hash
        try {
          id = decodeURIComponent(hash)
        } catch {}
        const target = document.getElementById(id)
        if (target) {
          target.scrollIntoView({ behavior: 'instant' })
          return
        }
        if (request.mode === 'initial') pending = request
        // like a document still streaming in, a route whose target mounts later
        // (a lazy section) scrolls to it, unless the visitor moves first.
        else watchHash(id)
      }
      if (
        request.mode === 'initial' ||
        (request.mode === 'restore' && policy === 'restore')
      )
        return
      const resolved = session.active?.scrollGroup(entry.location.pathname)
      const group =
        resolved !== undefined && resolved === request.previousGroup
          ? resolved
          : request.entry?.scrollGroup
      const position = group !== undefined ? groups.get(group) : undefined
      if (position) window.scrollTo(position.x, position.y)
      else if (group === undefined) window.scrollTo(0, 0)
    },
  })
  function watchHash(id: string) {
    const inputs = ['wheel', 'touchstart', 'keydown', 'pointerdown'] as const
    const observer = new MutationObserver(() => {
      const target = document.getElementById(id)
      if (!target) return
      stop()
      target.scrollIntoView({ behavior: 'instant' })
    })
    function stop() {
      observer.disconnect()
      for (const type of inputs) window.removeEventListener(type, stop, true)
      stopHashWatch = undefined
    }
    observer.observe(document.body, { childList: true, subtree: true })
    for (const type of inputs) window.addEventListener(type, stop, true)
    stopHashWatch = stop
  }
  const stopRetaining = session.subscribe(retainCurrent)
  const initialEntry = session.entry()
  if (session.isCommitted(initialEntry)) session.commit(initialEntry)
  function pop(event: PopStateEvent) {
    if (isStale()) return window.location.reload()
    const target = historyEntry(event.state)
    const href = currentHref()
    if (reversal && target?.key === reversal.key) {
      reversal.resolve(true)
      reversal = undefined
      return
    }
    reversal?.resolve(false)
    reversal = undefined
    const replay = target?.key === confirmed?.key ? confirmed : undefined
    if (confirmed && confirmed !== replay) confirmed.resolve()
    confirmed = undefined
    if (
      !replay &&
      session.active?.hasBlockers &&
      current &&
      target &&
      target.index !== current.index
    ) {
      const previous = current
      const delta = target.index - previous.index
      const restored = Promise.withResolvers<boolean>()
      if (
        session.active.blockTransition('pop', href, async () => {
          if (!(await restored.promise) || current?.key !== previous.key) return
          const result = Promise.withResolvers<void>()
          confirmed = { key: target.key, resolve: result.resolve }
          window.history.go(delta)
          await result.promise
        })
      ) {
        session.active.cancelPending()
        reversal = { key: previous.key, resolve: restored.resolve }
        window.history.go(-delta)
        return
      }
    }
    remember()
    current = target
    pending = { href: current?.href ?? href, mode: 'restore', entry: current }
    void run((navigation) => navigation.restore(href, target))
      .catch(console.error)
      .finally(() => replay?.resolve())
  }
  window.addEventListener('popstate', pop)
  return () => {
    window.removeEventListener('popstate', pop)
    stopHashWatch?.()
    window.history.scrollRestoration = restoration
    reversal?.resolve(false)
    confirmed?.resolve()
    stopRetaining()
    for (const saved of retained.values()) saved.release()
    detach()
  }
}

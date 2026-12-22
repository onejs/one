import {
  parseRoutePattern,
  type PageRoute,
  type RouteManifest,
} from '@one/route-manifest'
import { matchRoute, type RouteMatch, type RouteParams } from '@one/route-manifest/match'
import {
  applySearchParams,
  external,
  getLocation,
  queryParams,
  resolveHref,
  visiblePath,
} from './navigationLocation'
import { NavigationSession, sessionKey, subscribe } from './navigationSession'
import { splitRoot, type SplitNavigationOptions } from './splitScope'
import { RouteValidationError, validateParams } from './validateParams'
import type { NavigationTransition, TransitionBlocker } from './blockerTypes'
import type { NavigationTarget, SearchUpdate } from './navigationLocation'
import type { RouteModuleCache } from './routeModules'
import type { ScreenOptions } from './Stack'
import type { RouteModule } from '@one/route-manifest'
import type { InitialRouteData } from '@one/route-manifest/loaders'

export type { NavigationTarget, SearchUpdate } from './navigationLocation'
export type ScrollPolicy = boolean | 'restore'

export type NavigationOptions = {
  scroll?: boolean
  scrollGroup?: string
  mask?: { href: NavigationTarget; unmaskOnReload?: boolean }
  // id of the Zoom.Source the new screen grows out of and shrinks back into
  zoom?: string
}

export interface Location {
  href: string
  pathname: string
  search: string
  hash: string
  params: RouteParams
  match?: RouteMatch<PageRoute>
}

export function routeParamsWithDefaults(params: RouteParams, defaults?: RouteParams) {
  return defaults === undefined ? params : { ...defaults, ...params }
}

export interface Entry {
  key: number
  location: Location
  tabEntryKey?: number
  // preserves enclosing nested-layout frame keys when an inner navigator prunes
  // the earlier entry that originally mounted that layout.
  layoutKeys?: ReadonlyMap<string, number>
  intercept?: { background: Entry; owner: string; slot: string }
  zoom?: string
  splitRoot?: string
}

function layoutInstanceId(layout: RouteModule, params: RouteParams): string {
  const values = layout.segments.flatMap((segment) =>
    'name' in segment ? [params[segment.name]] : [],
  )
  return JSON.stringify([layout.file, layout.pattern, ...values])
}

function inheritLayoutKeys(
  location: Location,
  source: Entry | undefined,
): ReadonlyMap<string, number> | undefined {
  if (!source || source.intercept) return undefined
  const match = location.match
  const sourceMatch = source.location.match
  if (!match || !sourceMatch) return undefined
  let inherited: Map<string, number> | undefined
  for (let depth = 1; depth < match.route.layouts.length; depth++) {
    const layout = match.route.layouts[depth]
    const sourceLayout = sourceMatch.route.layouts[depth]
    if (!sourceLayout) break
    const id = layoutInstanceId(layout, match.params)
    if (id !== layoutInstanceId(sourceLayout, sourceMatch.params)) break
    const frameKey = source.layoutKeys?.get(id) ?? source.key
    inherited ??= new Map()
    inherited.set(id, frameKey)
  }
  return inherited
}

function nativeReplaceIndex(
  entries: readonly Entry[],
  index: number,
  current: Entry,
  destination: Location,
) {
  const source = current.location.match
  const target = destination.match
  if (!current.layoutKeys || !source || !target) return index
  for (const [depth, layout] of source.route.layouts.entries()) {
    const id = layoutInstanceId(layout, source.params)
    const nextLayout = target.route.layouts[depth]
    if (nextLayout && id === layoutInstanceId(nextLayout, target.params)) continue
    const replacedKey = current.layoutKeys.get(id)
    if (replacedKey === undefined) break
    const start = entries.findIndex(
      (entry) => entry.key === replacedKey || entry.layoutKeys?.get(id) === replacedKey,
    )
    if (start >= 0 && start < index) return start
    break
  }
  return index
}

type RouteEventData = {
  transitionStart: { closing: boolean }
  transitionEnd: { closing: boolean }
  gestureCancel: undefined
  sheetDetentChange: { index: number; stable: boolean }
  tabPress: undefined
}

export type RouteEvent = {
  [Type in keyof RouteEventData]: { type: Type; data: RouteEventData[Type] }
}[keyof RouteEventData]

type BasicNavigationEvent = {
  [Type in 'state' | 'focus' | 'blur' | 'beforeRemove']: { type: Type }
}['state' | 'focus' | 'blur' | 'beforeRemove']

export type NavigationEvent = (BasicNavigationEvent | RouteEvent) & {
  target?: string
  defaultPrevented?: boolean
  preventDefault?(): void
}

type RouteEventListener = (event: RouteEvent & { target: string }) => void

export type LoadingState = 'loading' | 'loaded'

export interface NavigationState {
  index: number
  entries: readonly Entry[]
  routes: readonly PageRoute[]
}

export interface HistoryEntry {
  key: number
  index: number
  href: string
  visibleHref: string
  unmaskOnReload?: boolean
  scroll?: boolean
  scrollGroup?: string
}

export interface NavigationHost {
  push?(entry: HistoryEntry): void
  replace?(entry: HistoryEntry): void
  go?(delta: number, undo?: true): void
  commit?(entry: Entry): void
  open(href: string): void
}

type NativeTabSelection = (from: Location, to: Location) => Promise<boolean> | undefined
type ScreenIdentity = (location: Location) => string | undefined
// returns the tabs layout's own back action, or undefined to pass back to its parent
export type TabsBack = () => (() => void) | undefined

const layoutId = (layout: RouteModule) => layout.file + '\n' + layout.pattern

export {
  applySearchParams,
  displayHref,
  queryParams,
  resolveHref,
} from './navigationLocation'
const emptyScreenOptions: ReadonlyMap<number, ScreenOptions> = new Map()

function isPromiseLike<T>(value: T | PromiseLike<T>): value is PromiseLike<T> {
  return (
    typeof value === 'object' &&
    value !== null &&
    'then' in value &&
    typeof value.then === 'function'
  )
}

export class Navigation {
  readonly #session: NavigationSession
  get [sessionKey]() {
    return this.#session
  }
  #next = 0
  #nextProvisionalKey = -1
  #base = 0
  #removeListeners = new Map<number, Set<(event: NavigationEvent) => void>>()
  #routeEventListeners = new Map<number, Set<RouteEventListener>>()
  #removalPolicyListeners = new Set<() => void>()
  #removalHoldListeners = new Set<() => void>()
  #removalPolicy: ReadonlySet<number> = new Set()
  #nativeBlockers = new Map<number, Set<TransitionBlocker>>()
  #blockers = new Set<TransitionBlocker>()
  #nativeTabSelections = new Set<NativeTabSelection>()
  #screenIdentities = new Set<ScreenIdentity>()
  #selectingNativeTab?: Promise<void>
  #scrollGroups = new Map<string, number>()
  #scrollPolicies = new Map<symbol, ScrollPolicy>()
  #optionListeners = new Set<() => void>()
  #screenOptions = new Map<string | undefined, ReadonlyMap<number, ScreenOptions>>()
  #loadListeners = new Set<(state: LoadingState) => void>()
  #loadState: LoadingState = 'loaded'
  #restoredPathname?: string
  #intent = 0
  #blockAttempt = 0
  #searchUpdate?: { from: string; href: string }
  readonly #intercepted = new Map<
    string,
    (PageRoute & { slot: string; owner: string })[]
  >()
  #seededCount = 0
  // clearHistory dropped entries the browser still holds
  #cleared = false
  #immediateLayouts = new Map<string, number>()
  #stagedCard?: { entry: Entry; source: Entry; ready: boolean }
  #stagedCardListeners = new Set<() => void>()
  #tabsBacks = new Map<string, TabsBack>()

  getStagedCard = () => this.#stagedCard

  subscribeStagedCard = (listener: () => void) => {
    return subscribe(this.#stagedCardListeners, listener)
  }

  stageCard(href: string, phase: 'prepare' | 'ready' | 'cancel') {
    const source = this.entry()
    const staged = this.#stagedCard
    if (phase !== 'prepare') {
      if (!staged || staged.entry.location.href !== href) return
      if (phase === 'cancel') this.#releaseStagedCard()
      else if (staged.source === source) staged.ready = true
      return
    }
    const location = this.resolve(href)
    if (
      !location?.match ||
      (staged?.source === source && staged.entry.location.href === location.href)
    )
      return
    this.#stagedCard = {
      source,
      entry: {
        key: this.#next++,
        location,
        layoutKeys: inheritLayoutKeys(location, source),
      },
      ready: false,
    }
    for (const listener of this.#stagedCardListeners) listener()
  }

  #releaseStagedCard() {
    if (!this.#stagedCard) return
    this.#stagedCard = undefined
    for (const listener of this.#stagedCardListeners) listener()
  }

  constructor(
    manifest: RouteManifest,
    href: string,
    initialHistory?: HistoryEntry,
    private readonly prepare?: (
      location: Location,
    ) => string | undefined | Promise<string | undefined>,
    private readonly modules?: RouteModuleCache,
    initial?: InitialRouteData,
    session = new NavigationSession(manifest, href, initialHistory, initial),
  ) {
    this.#session = session
    for (const route of manifest.pages) {
      if (!route.slot || !route.intercept) continue
      const slotPath = '/@' + route.slot + '/'
      const owner = route.layouts.findLast((layout) => !layout.file.includes(slotPath))
      if (!owner) continue
      const pattern = route.intercept.pattern
      const routes = this.#intercepted.get(owner.file) ?? []
      routes.push({
        ...route,
        pattern,
        segments: parseRoutePattern(pattern),
        slot: route.slot,
        owner: owner.file,
      })
      this.#intercepted.set(owner.file, routes)
    }
    this.#base = initialHistory?.index ?? 0
    const key = initialHistory?.key ?? 0
    this.#next = key + 1
    session.active = this
  }

  getSnapshot = () => this.#session.state
  consumeImmediatePublish() {
    return this.#session.consumeImmediatePublish()
  }
  subscribe = (listener: () => void) => this.#session.subscribe(listener)

  registerScrollPolicy(policy: ScrollPolicy) {
    const key = Symbol()
    this.#scrollPolicies.set(key, policy)
    return () => {
      this.#scrollPolicies.delete(key)
    }
  }

  scrollPolicy() {
    let policy: ScrollPolicy | undefined
    for (const entry of this.#scrollPolicies.values()) policy = entry
    return policy
  }

  registerScrollGroup(pathname: string) {
    const group = pathname.replace(/\/$/, '')
    this.#scrollGroups.set(group, (this.#scrollGroups.get(group) ?? 0) + 1)
    return () => {
      const remaining = (this.#scrollGroups.get(group) ?? 0) - 1
      if (remaining > 0) this.#scrollGroups.set(group, remaining)
      else this.#scrollGroups.delete(group)
    }
  }

  scrollGroup(pathname: string) {
    let best: string | undefined
    for (const group of this.#scrollGroups.keys()) {
      if (
        (best === undefined || group.length > best.length) &&
        (pathname === group || pathname.startsWith(group + '/'))
      )
        best = group
    }
    return best
  }

  getValidationState = () => this.#session.getValidationState()
  subscribeValidation = (listener: () => void) =>
    this.#session.subscribeValidation(listener)

  onLoadState = (listener: (state: LoadingState) => void) => {
    return subscribe(this.#loadListeners, listener)
  }

  subscribeBlocker(blocker: TransitionBlocker) {
    return subscribe(this.#blockers, blocker)
  }

  // a mounted tabs layout's back changes what the system back does on the same history
  registerTabsBack(layout: RouteModule, back: TabsBack) {
    const id = layoutId(layout)
    this.#tabsBacks.set(id, back)
    this.#session.notify()
    return () => {
      if (this.#tabsBacks.get(id) !== back) return
      this.#tabsBacks.delete(id)
      this.#session.notify()
    }
  }

  tabsBack(layout: RouteModule) {
    return this.#tabsBacks.get(layoutId(layout))
  }

  subscribeNativeTabSelection(select: NativeTabSelection) {
    return subscribe(this.#nativeTabSelections, select)
  }

  registerImmediateLayout(layout: string) {
    this.#immediateLayouts.set(layout, (this.#immediateLayouts.get(layout) ?? 0) + 1)
    return () => {
      const count = this.#immediateLayouts.get(layout)!
      if (count === 1) this.#immediateLayouts.delete(layout)
      else this.#immediateLayouts.set(layout, count - 1)
    }
  }

  registerScreenIdentity(identify: ScreenIdentity) {
    return subscribe(this.#screenIdentities, identify)
  }

  screenIdentity(location: Location) {
    for (const identify of this.#screenIdentities) {
      const id = identify(location)
      if (id !== undefined) return { identify, id }
    }
  }

  #selectNativeTab(to: Location, commit: () => void) {
    if (process.env.ONE_PLATFORM === 'web') return commit()
    const from = this.entry().location
    for (const select of this.#nativeTabSelections) {
      const selection = select(from, to)
      if (!selection) continue
      const pending = selection
        .then((accepted) => {
          if (accepted) commit()
        })
        .finally(() => {
          if (this.#selectingNativeTab === pending) this.#selectingNativeTab = undefined
        })
      this.#selectingNativeTab = pending
      return pending
    }
    commit()
  }

  get hasBlockers() {
    return this.#blockers.size > 0
  }

  blockTransition(
    historyAction: NavigationTransition['historyAction'],
    nextLocation: string,
    proceed: () => Promise<void>,
  ) {
    const entry = this.entry()
    const attempt = ++this.#blockAttempt
    const transition = {
      currentLocation: visiblePath(entry.location.href),
      nextLocation,
      historyAction,
    }
    for (const blocker of this.#blockers) {
      if (
        blocker(transition, async () => {
          if (this.#blockAttempt === attempt && this.entry() === entry) await proceed()
        })
      )
        return true
    }
    return false
  }

  subscribeBeforeRemove(key: number, listener: (event: NavigationEvent) => void) {
    let listeners = this.#removeListeners.get(key)
    const first = !listeners
    if (!listeners) {
      listeners = new Set()
      this.#removeListeners.set(key, listeners)
    }
    listeners.add(listener)
    if (first) this.#removalHoldChanged()
    return () => {
      if (listeners.delete(listener) && !listeners.size) {
        this.#removeListeners.delete(key)
        this.#removalHoldChanged()
      }
    }
  }

  // whether a blocker or a beforeRemove listener may refuse to let the entry go
  mayHoldRemoval(key: number) {
    return this.#nativeBlockers.has(key) || this.#removeListeners.has(key)
  }

  subscribeNativeBlocker(key: number, blocker: TransitionBlocker) {
    let blockers = this.#nativeBlockers.get(key)
    const first = !blockers
    if (!blockers) {
      blockers = new Set()
      this.#nativeBlockers.set(key, blockers)
    }
    blockers.add(blocker)
    if (first) this.#publishNativeRemovalPolicy()
    return () => {
      if (blockers.delete(blocker) && !blockers.size) {
        this.#nativeBlockers.delete(key)
        this.#publishNativeRemovalPolicy()
      }
    }
  }

  getNativeRemovalPolicy = () => this.#removalPolicy

  subscribeNativeRemovalPolicy = (listener: () => void) => {
    return subscribe(this.#removalPolicyListeners, listener)
  }

  #publishNativeRemovalPolicy() {
    this.#removalPolicy = new Set(this.#nativeBlockers.keys())
    for (const listener of this.#removalPolicyListeners) listener()
    this.#removalHoldChanged()
  }

  // hears every change to what mayHoldRemoval answers
  subscribeRemovalHold(listener: () => void) {
    return subscribe(this.#removalHoldListeners, listener)
  }

  #removalHoldChanged() {
    for (const listener of this.#removalHoldListeners) listener()
  }

  subscribeRouteEvent(key: number, listener: RouteEventListener) {
    const listeners = this.#routeEventListeners.get(key) ?? new Set<RouteEventListener>()
    listeners.add(listener)
    this.#routeEventListeners.set(key, listeners)
    return () => {
      if (listeners.delete(listener) && !listeners.size)
        this.#routeEventListeners.delete(key)
    }
  }

  emitRouteEvent(key: number, event: RouteEvent) {
    const listeners = this.#routeEventListeners.get(key)
    if (!listeners) return
    const message = { ...event, target: String(key) }
    for (const listener of [...listeners]) listener(message)
  }

  subscribeOptions = (listener: () => void) => {
    return subscribe(this.#optionListeners, listener)
  }

  getScreenOptions(layout: string | undefined) {
    return this.#screenOptions.get(layout) ?? emptyScreenOptions
  }

  setOptions(key: number, layout: string | undefined, options: ScreenOptions) {
    const screens = this.getScreenOptions(layout)
    const previous = screens.get(key)
    const current = new Map(Object.entries(previous ?? {}))
    if (
      Object.entries(options).every(([name, value]) =>
        Object.is(current.get(name), value),
      )
    )
      return
    this.#screenOptions.set(
      layout,
      new Map(screens).set(key, { ...previous, ...options }),
    )
    for (const listener of this.#optionListeners) listener()
  }

  attach(host: NavigationHost) {
    return this.#session.attach(host)
  }

  restore(href: string, history?: HistoryEntry) {
    this.#searchUpdate = undefined
    return this.#runIntent((intent) => this.#restoreLocation(href, history, intent))
  }

  async #restoreLocation(
    href: string,
    history: HistoryEntry | undefined,
    intent: number,
  ) {
    const { entries, routes } = this.#session.state
    if (history) {
      const index = entries.findIndex(
        (entry) => entry.key === history.key && entry.location.href === history.href,
      )
      if (index !== -1) {
        const location = entries[index].location
        const redirect = this.prepare && (await this.#prepareLocation(location))
        if (intent !== this.#intent) return
        if (!this.#allowRemoval(entries, index)) {
          this.#session.host?.go?.(this.#session.state.index - index, true)
          return
        }
        this.#publish(entries, index)
        if (redirect) await this.replace(redirect)
        return
      }
    }
    const location = getLocation(routes, history?.href ?? href)
    const redirect = this.prepare && (await this.#prepareLocation(location))
    if (intent !== this.#intent) return
    const key = history?.key ?? this.#next++
    const next = [{ key, location }]
    if (!this.#allowRemoval(next, 0)) {
      if (history)
        this.#session.host?.go?.(
          this.#browserIndex(this.#session.state.index) - history.index,
          true,
        )
      return
    }
    this.#base = history?.index ?? 0
    this.#seededCount = 0
    this.#cleared = false
    this.#next = Math.max(key + 1, this.#next)
    this.#publish(next, 0)
    if (redirect) await this.replace(redirect)
  }

  resolve(href: NavigationTarget, from = this.entry().location.href) {
    return this.#session.resolve(resolveHref(href), from)
  }

  entry() {
    return this.#session.state.entries[this.#session.state.index]
  }

  provisionalEntry(location: Location): Entry {
    return { key: this.#nextProvisionalKey--, location }
  }

  markRestoredLaunch() {
    this.#restoredPathname = this.entry().location.pathname
  }

  isRestoredLaunch() {
    return this.#restoredPathname !== undefined
  }

  settledRevision() {
    if (this.#loadState === 'loaded') return this.#intent
  }

  seedBackStack(locations: readonly Location[]) {
    if (
      this.#session.host ||
      this.#session.state.entries.length !== 1 ||
      !locations.length
    )
      return
    const entries = locations.map((location) => ({ key: this.#next++, location }))
    this.#seededCount = entries.length
    this.#publish([...entries, this.entry()], entries.length)
  }

  commit(entry: Entry) {
    this.#session.commit(entry)
  }
  isCommitted(entry: Entry) {
    return this.#session.isCommitted(entry)
  }
  subscribeToCommit(listener: (entry: Entry) => void) {
    return this.#session.subscribeToCommit(listener)
  }

  // the browser never holds the seeded entries, so its index leaves them out. after a
  // reload it is the number of entries that history.go() can go back
  #browserIndex(index: number) {
    return this.#base + index - this.#seededCount
  }

  canGoBack = () => this.#base + this.#session.state.index > 0
  canDismiss = this.canGoBack

  back = () => this.dismiss()

  dismiss = (count = 1) => {
    if (this.#selectingNativeTab) {
      void this.#selectingNativeTab.then(() => this.dismiss(count))
      return
    }
    const steps = Math.min(
      this.#base + this.#session.state.index,
      Math.max(0, Math.trunc(count)),
    )
    if (!steps) return
    this.cancelPending()
    if (this.#session.host?.go) {
      const target = this.#session.state.index - steps
      // with nothing seeded or cleared, every entry behind this one is the browser's,
      // those from before a reload included
      if (target >= this.#seededCount || (!this.#seededCount && !this.#cleared)) {
        this.#session.host.go(-steps)
      } else {
        const next = Math.max(0, target)
        this.#pop(this.#session.state.index - next, false, () => {
          const entry = this.entry()
          this.#seededCount = next
          this.#session.host?.replace?.({
            key: entry.key,
            index: this.#browserIndex(next),
            href: entry.location.href,
            visibleHref: visiblePath(entry.location.href),
          })
        })
      }
    } else {
      this.#pop(steps, false)
    }
  }

  completeNativeDismiss(count: number) {
    this.cancelPending()
    this.#pop(count, true)
  }

  #pop(count: number, completedNatively: boolean, afterCommit?: () => void) {
    const { entries, index } = this.#session.state
    const next = Math.max(0, index - count)
    if (index === next) return
    if (completedNatively) {
      this.#allowRemoval(entries, next, false)
      this.#publish(entries, next)
      afterCommit?.()
      return
    }
    const intent = this.#intent
    const commit = () => {
      if (!this.#allowRemoval(entries, next) || this.#intent !== intent) return
      return this.#selectNativeTab(entries[next].location, () => {
        if (this.#intent === intent) {
          this.#publish(entries, next)
          afterCommit?.()
        }
      })
    }
    if (!this.#blockNativeRemoval(entries, next, 'pop', commit)) void commit()
  }

  dismissAll = () => this.dismiss(this.#base + this.#session.state.index)

  clearHistory = (layout?: RouteModule) => {
    this.#cleared = true
    const { entries, index } = this.#session.state
    const current = this.entry()
    const prior = layout
      ? entries
          .slice(0, index)
          .filter(
            (entry) =>
              !entry.location.match?.route.layouts.some(
                (owner) => owner.file === layout.file,
              ),
          )
      : []
    if (entries.length === prior.length + 1) return
    const next = [...prior, current]
    this.cancelPending()
    this.#allowRemoval(next, prior.length, false)
    const browserIndex = this.#browserIndex(index)
    this.#seededCount = Math.min(this.#seededCount, prior.length)
    this.#base = this.#session.host?.go
      ? browserIndex - prior.length + this.#seededCount
      : 0
    this.#publish(next, prior.length)
  }

  push = (href: NavigationTarget, options?: NavigationOptions) =>
    this.#change('push', href, options)

  selectTab(href: string, restore?: Entry, immediate = false) {
    return this.#change('push', href, undefined, false, 0, false, restore, immediate)
  }

  discardInactiveTabEntries(keys: ReadonlySet<number>) {
    const active = this.entry()
    if (keys.has(active.tabEntryKey ?? active.key)) return
    const { entries } = this.#session.state
    const retained = entries.filter((entry) => !keys.has(entry.tabEntryKey ?? entry.key))
    if (retained.length === entries.length) return
    const index = retained.indexOf(active)
    if (this.#allowRemoval(retained, index)) this.#publish(retained, index)
  }

  dismissTabEntries(
    removedKeys: ReadonlySet<number>,
    targetEntry: Entry,
    completedNatively: boolean,
  ) {
    const { entries, index } = this.#session.state
    const activeEntries = entries.slice(0, index + 1)
    const targetIndex = activeEntries.indexOf(targetEntry)
    if (targetIndex < 0) return
    const trailingOnlyRemoved =
      targetIndex < index &&
      activeEntries
        .slice(targetIndex + 1)
        .every((entry) => removedKeys.has(entry.tabEntryKey ?? entry.key))
    if (trailingOnlyRemoved) {
      if (completedNatively) this.completeNativeDismiss(index - targetIndex)
      else this.dismiss(index - targetIndex)
      return
    }
    const retained = activeEntries.filter(
      (entry) => !removedKeys.has(entry.tabEntryKey ?? entry.key),
    )
    if (retained.length === activeEntries.length) return
    const nextEntries =
      retained.at(-1) === targetEntry
        ? retained
        : [
            ...retained,
            {
              key: this.#next++,
              location: targetEntry.location,
              tabEntryKey: targetEntry.tabEntryKey ?? targetEntry.key,
              layoutKeys: targetEntry.layoutKeys,
            },
          ]
    const nextIndex = nextEntries.length - 1
    this.cancelPending()
    if (completedNatively) {
      this.#allowRemoval(nextEntries, nextIndex, false)
      this.#publish(nextEntries, nextIndex)
      return
    }
    const intent = this.#intent
    const commit = () => {
      if (!this.#allowRemoval(nextEntries, nextIndex) || this.#intent !== intent) return
      this.#publish(nextEntries, nextIndex)
    }
    if (!this.#blockNativeRemoval(nextEntries, nextIndex, 'pop', commit)) commit()
  }

  replace = (href: NavigationTarget, options?: NavigationOptions) =>
    this.#change('replace', href, options)

  navigate = (href: NavigationTarget, options?: NavigationOptions) =>
    this.#change('navigate', href, options)

  replaceCurrent = (href: NavigationTarget) =>
    this.#change('replace', href, undefined, true)

  setParams = (params: SearchUpdate = {}) => this.updateSearch(params, true)

  updateSearch = (
    params: Record<string, unknown>,
    replace: boolean,
    from = this.entry().location.href,
  ) => {
    const base = this.#searchUpdate?.from === from ? this.#searchUpdate.href : from
    const next = { from, href: applySearchParams(base, params) }
    this.#searchUpdate = next
    return this.#change(
      replace ? 'replace' : 'push',
      next.href,
      undefined,
      replace,
    ).finally(() => {
      if (this.#searchUpdate === next) this.#searchUpdate = undefined
    })
  }

  cancelPending() {
    this.#intent++
    this.#searchUpdate = undefined
    if (this.#session.getValidationState().status === 'validating')
      this.#session.setValidation({ status: 'idle' })
    this.#notifyLoadState('loaded')
  }

  #finishIntent(intent: number) {
    if (intent === this.#intent) {
      if (this.#session.getValidationState().status === 'validating')
        this.#session.setValidation({ status: 'idle' })
      this.#notifyLoadState('loaded')
    }
  }

  #runIntent(run: (intent: number) => void | Promise<void>): Promise<void> {
    if (this.#selectingNativeTab)
      return this.#selectingNativeTab.then(() => this.#runIntent(run))
    const intent = ++this.#intent
    try {
      const pending = run(intent)
      if (pending && typeof pending.then === 'function') {
        return pending.finally(() => this.#finishIntent(intent))
      }
      this.#finishIntent(intent)
      return Promise.resolve()
    } catch (error) {
      this.#finishIntent(intent)
      return Promise.reject(error)
    }
  }

  #prepareLocation(location: Location) {
    this.#notifyLoadState('loading')
    return this.prepare?.(location)
  }

  #prepareLocationSync(location: Location) {
    const result = this.prepare?.(location)
    if (isPromiseLike(result)) {
      this.#notifyLoadState('loading')
    }
    return result
  }

  #notifyLoadState(state: LoadingState) {
    if (state === this.#loadState) return
    this.#loadState = state
    for (const listener of this.#loadListeners) listener(state)
  }

  #change(
    operation: 'push' | 'replace' | 'navigate',
    href: NavigationTarget,
    options?: SplitNavigationOptions,
    preserveKey = false,
    redirects = 0,
    unblocked = false,
    tabEntry?: Entry,
    immediate = false,
  ): Promise<void> {
    if (this.#searchUpdate?.href !== href) this.#searchUpdate = undefined
    return this.#runIntent((intent) =>
      this.#changeLocation(
        operation,
        href,
        options,
        preserveKey,
        redirects,
        intent,
        unblocked,
        tabEntry,
        immediate,
      ),
    )
  }

  #changeLocation(
    operation: 'push' | 'replace' | 'navigate',
    href: NavigationTarget,
    options: SplitNavigationOptions | undefined,
    preserveKey: boolean,
    redirects: number,
    intent: number,
    unblocked: boolean,
    tabEntry: Entry | undefined,
    immediate: boolean,
  ): void | Promise<void> {
    const target = resolveHref(href)
    if (external.test(target)) {
      this.#session.host?.open(target)
      return
    }
    const { entries, index, routes } = this.#session.state
    const current = this.entry()
    const background = current.intercept?.background ?? current
    const layouts = background.location.match?.route.layouts ?? []
    const destination = getLocation(routes, target, current.location.href)
    let interception
    if (this.#session.host?.push && this.#intercepted.size) {
      const pathname = destination.href.split(/[?#]/, 1)[0]
      for (let i = layouts.length - 1; i >= 0; i--) {
        const routes = this.#intercepted.get(layouts[i].file)
        if (!routes) continue
        interception = matchRoute(routes, pathname)
        if (interception) break
      }
    }
    const location = interception
      ? getLocation([interception.route], target, current.location.href)
      : destination
    const identity = this.screenIdentity(location)
    if (operation === 'navigate') {
      if (location.href === current.location.href) return
      if (identity) {
        if (identity.identify(current.location) === identity.id) {
          operation = 'replace'
          preserveKey = true
        }
      } else {
        const previous = entries
          .slice(0, index)
          .findLastIndex((entry) => entry.location.href === location.href)
        if (previous >= 0) {
          this.dismiss(index - previous)
          return
        }
      }
    } else if (
      operation === 'replace' &&
      identity &&
      identity.identify(current.location) === identity.id
    ) {
      preserveKey = true
    }
    if (
      operation === 'replace' &&
      location.href === current.location.href &&
      !options?.mask
    )
      return
    if (!unblocked && this.#blockers.size) {
      const action = operation === 'replace' ? 'replace' : 'push'
      const nextLocation = options?.mask
        ? resolveHref(options.mask.href)
        : visiblePath(location.href)
      if (
        this.blockTransition(action, nextLocation, () =>
          this.#change(
            operation,
            href,
            options,
            preserveKey,
            redirects,
            true,
            tabEntry,
            immediate,
          ),
        )
      )
        return
    }
    const prepared = this.prepare ? this.#prepareLocationSync(location) : undefined
    if (isPromiseLike(prepared)) {
      return this.#changeLocationAsync(
        prepared,
        operation,
        options,
        preserveKey,
        redirects,
        intent,
        unblocked,
        tabEntry,
        immediate,
        entries,
        index,
        current,
        background,
        location,
        interception,
        identity,
      )
    }
    if (typeof prepared === 'string' && prepared !== location.href) {
      if (redirects >= 10) throw new Error('One loader redirect loop')
      return this.#change(operation, prepared, options, false, redirects + 1, unblocked)
    }
    if (this.modules && location.match) {
      const loaded = this.modules.getLoaded(location.match.route.file)
      if (!loaded) {
        return this.#changeLocationAsync(
          undefined,
          operation,
          options,
          preserveKey,
          redirects,
          intent,
          unblocked,
          tabEntry,
          immediate,
          entries,
          index,
          current,
          background,
          location,
          interception,
          identity,
        )
      }
      const { validateParams: validate, validateRoute } = loaded
      const lastValidatedHref = location.href
      if (!validate && !validateRoute) {
        this.#session.setValidation({ status: 'valid', lastValidatedHref })
      } else {
        this.#session.setValidation({ status: 'validating', lastValidatedHref })
        try {
          const params = location.params
          if (validate) validateParams(validate, params)
          if (validateRoute) {
            const result = validateRoute({
              params,
              href: location.href,
              pathname: location.pathname,
              search: queryParams(location.search),
            })
            if (isPromiseLike(result)) {
              return this.#finishValidationAsync(
                result,
                lastValidatedHref,
                operation,
                options,
                preserveKey,
                intent,
                tabEntry,
                immediate,
                entries,
                index,
                current,
                background,
                location,
                interception,
                identity,
              )
            }
            if (result && !result.valid)
              throw new RouteValidationError(
                result.error || 'Route validation failed',
                result.details,
              )
          }
          this.#session.setValidation({ status: 'valid', lastValidatedHref })
        } catch (error) {
          if (intent !== this.#intent) return
          this.#session.setValidation({
            status: 'error',
            lastValidatedHref,
            error: error instanceof Error ? error : new Error(String(error)),
          })
          throw error
        }
      }
    }
    if (intent !== this.#intent) return
    return this.#commitLocation(
      operation,
      options,
      preserveKey,
      intent,
      tabEntry,
      // on the web, a route whose code, data and styles are in hand commits in the event
      // that chose it, so the next screen paints in the next frame
      immediate || process.env.ONE_PLATFORM === 'web',
      entries,
      index,
      current,
      background,
      location,
      interception,
      identity,
    )
  }

  async #finishValidationAsync(
    pending: Promise<{
      valid: boolean
      error?: string
      details?: Record<string, unknown>
    } | void>,
    lastValidatedHref: string,
    operation: 'push' | 'replace' | 'navigate',
    options: SplitNavigationOptions | undefined,
    preserveKey: boolean,
    intent: number,
    tabEntry: Entry | undefined,
    immediate: boolean,
    entries: readonly Entry[],
    index: number,
    current: Entry,
    background: Entry,
    location: Location,
    interception:
      | {
          route: PageRoute & { slot: string; owner: string }
          params: Record<string, string | string[]>
        }
      | undefined,
    identity: ReturnType<Navigation['screenIdentity']>,
  ): Promise<void> {
    try {
      const result = await pending
      if (intent !== this.#intent) return
      if (result && !result.valid)
        throw new RouteValidationError(
          result.error || 'Route validation failed',
          result.details,
        )
      this.#session.setValidation({ status: 'valid', lastValidatedHref })
    } catch (error) {
      if (intent !== this.#intent) return
      this.#session.setValidation({
        status: 'error',
        lastValidatedHref,
        error: error instanceof Error ? error : new Error(String(error)),
      })
      throw error
    }
    if (intent !== this.#intent) return
    return this.#commitLocation(
      operation,
      options,
      preserveKey,
      intent,
      tabEntry,
      immediate,
      entries,
      index,
      current,
      background,
      location,
      interception,
      identity,
    )
  }

  async #changeLocationAsync(
    prepared: Promise<string | undefined> | undefined,
    operation: 'push' | 'replace' | 'navigate',
    options: SplitNavigationOptions | undefined,
    preserveKey: boolean,
    redirects: number,
    intent: number,
    unblocked: boolean,
    tabEntry: Entry | undefined,
    immediate: boolean,
    entries: readonly Entry[],
    index: number,
    current: Entry,
    background: Entry,
    location: Location,
    interception:
      | {
          route: PageRoute & { slot: string; owner: string }
          params: Record<string, string | string[]>
        }
      | undefined,
    identity: ReturnType<Navigation['screenIdentity']>,
  ): Promise<void> {
    const redirect = prepared && (await prepared)
    if (intent !== this.#intent) return
    if (redirect && redirect !== location.href) {
      if (redirects >= 10) throw new Error('One loader redirect loop')
      return this.#change(operation, redirect, options, false, redirects + 1, unblocked)
    }
    if (this.modules && location.match) {
      const { validateParams: validate, validateRoute } = await this.modules.load(
        location.match.route.file,
      )
      if (intent !== this.#intent) return
      const lastValidatedHref = location.href
      this.#session.setValidation({ status: 'validating', lastValidatedHref })
      try {
        const params = location.params
        if (validate) validateParams(validate, params)
        if (validateRoute) {
          const result = await validateRoute({
            params,
            href: location.href,
            pathname: location.pathname,
            search: queryParams(location.search),
          })
          if (intent !== this.#intent) return
          if (result && !result.valid)
            throw new RouteValidationError(
              result.error || 'Route validation failed',
              result.details,
            )
        }
        this.#session.setValidation({ status: 'valid', lastValidatedHref })
      } catch (error) {
        if (intent !== this.#intent) return
        this.#session.setValidation({
          status: 'error',
          lastValidatedHref,
          error: error instanceof Error ? error : new Error(String(error)),
        })
        throw error
      }
    }
    if (intent !== this.#intent) return
    return this.#commitLocation(
      operation,
      options,
      preserveKey,
      intent,
      tabEntry,
      immediate,
      entries,
      index,
      current,
      background,
      location,
      interception,
      identity,
    )
  }

  #commitLocation(
    operation: 'push' | 'replace' | 'navigate',
    options: SplitNavigationOptions | undefined,
    preserveKey: boolean,
    intent: number,
    tabEntry: Entry | undefined,
    immediate: boolean,
    entries: readonly Entry[],
    index: number,
    current: Entry,
    background: Entry,
    location: Location,
    interception:
      | {
          route: PageRoute & { slot: string; owner: string }
          params: Record<string, string | string[]>
        }
      | undefined,
    identity: ReturnType<Navigation['screenIdentity']>,
  ) {
    const retained =
      identity &&
      entries
        .slice(index + 1)
        .find((entry) => identity.identify(entry.location) === identity.id)
    const prepared = this.#stagedCard
    const staged =
      operation === 'push' &&
      !interception &&
      !options?.zoom &&
      prepared?.ready &&
      prepared.source === current &&
      prepared.entry.location.href === location.href
        ? prepared.entry
        : undefined
    const key = preserveKey ? current.key : (retained?.key ?? staged?.key ?? this.#next++)
    const mask = options?.mask
    const next =
      operation !== 'replace'
        ? index + 1
        : process.env.VXRN_PLATFORM === 'ios' && !preserveKey && !interception
          ? nativeReplaceIndex(entries, index, current, location)
          : index
    const history: HistoryEntry = {
      key,
      index: this.#browserIndex(next),
      href: location.href,
      visibleHref: mask ? resolveHref(mask.href) : visiblePath(location.href),
      unmaskOnReload: mask?.unmaskOnReload,
      scroll: options?.scroll ?? (interception ? false : undefined),
      scrollGroup: options?.scrollGroup,
    }
    const intercept = interception && {
      background,
      owner: interception.route.owner,
      slot: interception.route.slot,
    }
    const restoredTabKey =
      tabEntry?.location.href === location.href
        ? (tabEntry.tabEntryKey ?? tabEntry.key)
        : preserveKey
          ? current.tabEntryKey
          : undefined
    const layoutSource =
      entries[next - 1] ?? (operation === 'replace' ? current : undefined)
    const layoutKeys = intercept
      ? undefined
      : preserveKey
        ? current.layoutKeys
        : inheritLayoutKeys(location, layoutSource)
    const currentSplit = current.splitRoot
    const match = location.match
    const replacedSplit =
      operation === 'replace' &&
      currentSplit &&
      match?.route.layouts.some(
        (layout) => layoutInstanceId(layout, match.params) === currentSplit,
      )
        ? currentSplit
        : undefined
    const nextEntries = [
      ...entries.slice(0, next),
      {
        key,
        location,
        intercept,
        tabEntryKey: restoredTabKey,
        layoutKeys,
        zoom: options?.zoom,
        splitRoot: options?.[splitRoot] ?? replacedSplit ?? tabEntry?.splitRoot,
      },
    ]
    const commit = () => {
      if (!this.#allowRemoval(nextEntries, next) || intent !== this.#intent) return
      return this.#selectNativeTab(location, () => {
        if (intent !== this.#intent) return
        if (operation === 'replace') this.#session.host?.replace?.(history)
        else this.#session.host?.push?.(history)
        this.#publish(nextEntries, next, immediate)
      })
    }
    if (
      !this.#blockNativeRemoval(
        nextEntries,
        next,
        operation === 'replace' ? 'replace' : 'push',
        commit,
      )
    )
      return commit()
  }

  *#removedEntries(entries: readonly Entry[], index: number) {
    const keys = new Set(entries.slice(0, index + 1).map((entry) => entry.key))
    const { entries: current, index: currentIndex } = this.#session.state
    for (let i = currentIndex; i >= 0; i--) {
      const entry = current[i]
      if (!keys.has(entry.key)) yield entry
    }
  }

  #blockNativeRemoval(
    entries: readonly Entry[],
    index: number,
    historyAction: NavigationTransition['historyAction'],
    commit: () => void | Promise<void>,
    bypassed?: ReadonlySet<TransitionBlocker>,
  ) {
    if (process.env.ONE_PLATFORM === 'web') return false
    if (!this.#nativeBlockers.size) return false
    const state = this.#session.state
    const intent = this.#intent
    for (const entry of this.#removedEntries(entries, index)) {
      const blockers = this.#nativeBlockers.get(entry.key)
      if (!blockers) continue
      const transition: NavigationTransition = {
        historyAction,
        currentLocation: visiblePath(entry.location.href),
        nextLocation: visiblePath(entries[index].location.href),
      }
      for (const blocker of blockers) {
        if (bypassed?.has(blocker)) continue
        if (
          blocker(transition, async () => {
            if (this.#session.state !== state || this.#intent !== intent) return
            const visited = new Set(bypassed)
            visited.add(blocker)
            if (!this.#blockNativeRemoval(entries, index, historyAction, commit, visited))
              await commit()
          })
        )
          return true
      }
    }
    return false
  }

  #allowRemoval(entries: readonly Entry[], index: number, canPrevent = true) {
    if (!this.#removeListeners.size) return true
    for (const { key } of this.#removedEntries(entries, index)) {
      const listeners = this.#removeListeners.get(key)
      if (!listeners) continue
      const event: NavigationEvent = {
        type: 'beforeRemove',
        target: String(key),
        defaultPrevented: false,
        preventDefault() {
          event.defaultPrevented = true
        },
      }
      for (const listener of listeners) listener(event)
      if (canPrevent && event.defaultPrevented) return false
    }
    return true
  }

  #publish(entries: readonly Entry[], index: number, immediate = false) {
    if (entries === this.#session.state.entries && index === this.#session.state.index)
      return
    const leaving = this.#session.state.entries[this.#session.state.index]
    const focused = typeof document === 'undefined' ? null : document.activeElement
    if (
      leaving !== entries[index] &&
      focused &&
      focused instanceof HTMLElement &&
      !(focused instanceof HTMLInputElement || focused instanceof HTMLTextAreaElement) &&
      !focused.isContentEditable
    )
      this.#session.focusMemory.set(leaving.key, new WeakRef(focused))
    if (
      entries !== this.#session.state.entries &&
      (this.#session.focusMemory.size || this.#screenOptions.size)
    ) {
      const keys = new Set<number>()
      for (const entry of entries) keys.add(entry.key)
      for (const key of this.#session.focusMemory.keys())
        if (!keys.has(key)) this.#session.focusMemory.delete(key)
      for (const [layout, screens] of this.#screenOptions) {
        let active: Map<number, ScreenOptions> | undefined
        for (const key of screens.keys()) {
          if (!keys.has(key)) (active ??= new Map(screens)).delete(key)
        }
        if (active?.size) this.#screenOptions.set(layout, active)
        else if (active) this.#screenOptions.delete(layout)
      }
    }
    if (this.#restoredPathname !== entries[index].location.pathname)
      this.#restoredPathname = undefined
    this.#session.state = { ...this.#session.state, entries, index }
    const next = entries[index].location.match?.route.layouts
    this.#session.immediate =
      immediate ||
      (this.#immediateLayouts.size > 0 &&
        leaving.location.match?.route.layouts.some(
          (layout) =>
            this.#immediateLayouts.has(layout.file) &&
            next?.some((candidate) => candidate.file === layout.file),
        ) === true)
    this.#session.notify()
    this.#session.immediate = false
    if (leaving !== entries[index]) this.#releaseStagedCard()
  }
}

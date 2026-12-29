import { startTransition, type ReactNode, type ReactPortal } from 'react'
import {
  commitClass,
  isClassComponent,
  renderClass,
  type CapturedError,
  type ClassState,
} from './classComponent'
import {
  attachRef,
  defaultContextValue,
  matchesExternalSnapshot,
  renderWithHooks,
  type Effect,
  type Hook,
  type Owner,
  type RenderHooks,
} from './hooks'
import {
  commitQueue,
  createQueue,
  Default,
  Held,
  laneRecord,
  Store,
  Transition,
  updateQueue,
  Urgent,
  type Lane,
  type QueueState,
  type Update,
} from './lanes'
import { longestIncreasing } from './longestIncreasing'
import {
  ActivityType,
  ConsumerType,
  ContextType,
  ElementType,
  ForwardRefType,
  FragmentType,
  getInternals,
  isThenable,
  LazyType,
  MemoType,
  PortalType,
  ProfilerType,
  reactType,
  readGetter,
  readThenable,
  StrictModeType,
  SuspenseType,
} from './reactBridge'
import {
  isInputActive,
  renderKind,
  type ComponentRender,
  type RenderCause,
  type RenderDiagnostics,
  type RenderHighlight,
  type RenderHook,
  type RenderTrigger,
} from './renderDiagnostics'
import { childTreeId, rootTreeId, type TreeId } from './treeId'
import type {
  DetachedHostTree,
  HostPreparation,
  HostProps,
  HydrationHost,
  MutationHost,
  RuntimeScheduler,
  Work,
} from './hostContract'
import type { RefreshRuntime, RefreshUpdate } from '@one/native-engine/types'

let preparingListRows = false
export let commitDepth = 0
// flushing during render or effects would reenter the current root
export let workDepth = 0
const listRenderBudgetMs = 0.75
const renderCommitBudgetMs = 0.6
const initialHostBudgetMs = 2
// a resumed slice leaves the end of its frame to the host.
const frameMarginMs = 3
// resumes closer than this share a frame; resumes further apart are not consecutive frames.
const minFrameIntervalMs = 4
const maxFrameIntervalMs = 34
// a lane with nothing to render for this long forgets what dropped its renders
const laneRestMs = 1000

export function startListPreparation(work: () => void) {
  startTransition(() => {
    const previous = preparingListRows
    preparingListRows = true
    try {
      work()
    } finally {
      preparingListRows = previous
    }
  })
}

const Root = 0
const Host = 1
const Text = 2
const Component = 3
const Fragment = 4
const Provider = 5
const Consumer = 6
const Portal = 7
const Suspense = 8
const Activity = 9
const Hidden = 1
const DirectText = 2
const Placement = 4
const Unchanged = 8
const HostHidden = 16
const HostPropsChanged = 32
const InitialChildrenPrepared = 64
// set by render when a function component used an effect hook, so commit skips hook scans otherwise.
const HasEffects = 128
const Visibility = Hidden | HostHidden
const BoundText = /* @__PURE__ */ Symbol('one.value.text')
const SuspensePrimary = /* @__PURE__ */ Symbol('one.suspense.primary')
type Tag =
  | typeof Root
  | typeof Host
  | typeof Text
  | typeof Component
  | typeof Fragment
  | typeof Provider
  | typeof Consumer
  | typeof Portal
  | typeof Suspense
  | typeof Activity

// versions of one provider share subscribers so a change skips the subtree between.
type Scope = {
  parent: Scope | null
  context: object
  value: unknown
  subscribers: Set<Owner>
}
type Props = HostProps
type FunctionState = {
  hooks: Hook[]
  contexts: NonNullable<RenderHooks['contexts']>
}
class Fiber<I, C, H> {
  detach: (() => void) | null = null
  hostParent: Fiber<I, C, H> | null = null
  child: Fiber<I, C, H> | null = null
  sibling: Fiber<I, C, H> | null = null
  alternate: Fiber<I, C, H> | null = null
  index = 0
  instance: I | null = null
  scope: Scope | null = null
  childScope: Scope | null = null
  functionState: FunctionState | null = null
  output: unknown = null
  flags = 0
  classState: ClassState | null = null

  constructor(
    readonly tag: Tag,
    readonly type: unknown,
    readonly key: string | null,
    public input: unknown,
    public props: Props,
    public parent: Fiber<I, C, H> | null,
    public container: C,
    public hostContext: H,
    public owner: Owner = tag === Host || tag === Text
      ? leafOwner
      : createOwner(parent?.owner ?? null),
  ) {}
}

type Checkpoint = {
  pass: number
  completed: number
  deleted: number
  placements: number
  retiredParents: number
  snapshots: number
}
type Capture = { kind: 'suspend' } | ({ kind: 'error' } & CapturedError)
type PassiveEffect<I, C, H> = {
  fiber: Fiber<I, C, H>
  work: Effect | (() => void)
}
declare global {
  var __oneDevJournalSyncPass:
    | ((component: string, causes: number, renderMs: number, commitMs: number) => void)
    | undefined
  var __oneJournalReactPass:
    | {
        (
          lane: number,
          causes: number,
          renderMs: number,
          yields: number,
          component: string,
          updateAgeMs: number,
        ): boolean
        (): void
        (completed: boolean): void
      }
    | undefined
}

type Pass<I, C, H> = {
  id: number
  timing: { renderMs: number; yields: number; component: string } | null
  lane: Lane
  // whether it renders only what nobody sees yet: hidden trees, and list rows ahead of a scroll
  unseen: boolean
  framePending: boolean
  initialHosts?: HostPreparation | null
  detachedTrees?: DetachedHostTree[]
  root: Fiber<I, C, H>
  update: QueueState<unknown, unknown>
  cursor: Fiber<I, C, H> | null
  completing: boolean
  completed: Fiber<I, C, H>[]
  deleted: Fiber<I, C, H>[]
  placements: Fiber<I, C, H>[] | null
  retiredParents: Fiber<I, C, H>[] | null
  snapshots: Array<{
    owner: Owner
    getSnapshot(): unknown
    value: unknown
    committed: unknown
  }> | null
  captures: Map<Owner, Capture> | null
  frozen: Set<Fiber<I, C, H>> | null
  trace: {
    renders: Map<Fiber<I, C, H>, ComponentRender>
    contextReaders?: WeakSet<Owner>
  } | null
  description: Child
  hydration: {
    host: HydrationHost<I, C, H>
    paths: Map<Fiber<I, C, H>, TreeId>
  } | null
}

type Child = {
  tag: Tag
  input: unknown
  type: unknown
  key: string | null
  props: Props
}

const emptyProps: Props = {}
const emptyClassContext = {}
const emptyHooks: Hook[] = []
const emptyContexts: FunctionState['contexts'] = []
const emptyFunctionState: FunctionState = { hooks: emptyHooks, contexts: emptyContexts }
let nextClientId = 0
const leafOwner: Owner = {
  parent: null,
  lane: 0,
  childLanes: 0,
  mounted: true,
  hidden: false,
  subscriptions: null,
  pendingStateUpdates: 0,
}

function object(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function describe(
  input: unknown,
  child: Child,
  isBindableText?: (value: unknown) => boolean,
) {
  child.input = input
  child.key = null
  child.props = emptyProps
  if (typeof input === 'object' && input !== null) {
    const marker = '$$typeof' in input ? input.$$typeof : null
    if (marker === ElementType && 'props' in input && object(input.props)) {
      const type = 'type' in input ? input.type : undefined
      child.type = type
      child.props = input.props
      child.key = 'key' in input && typeof input.key === 'string' ? input.key : null
      if (typeof type === 'string') {
        child.tag = Host
        return
      }
      const wrapper = reactType(type)
      child.tag =
        type === FragmentType || type === StrictModeType || type === ProfilerType
          ? Fragment
          : type === SuspenseType
            ? Suspense
            : type === ActivityType || type === SuspensePrimary
              ? Activity
              : wrapper === ContextType
                ? Provider
                : wrapper === ConsumerType
                  ? Consumer
                  : Component
      return
    }
    if (isBindableText?.(input)) {
      child.tag = Text
      child.type = BoundText
      return
    }
    if (marker === PortalType) {
      child.tag = Portal
      child.type = 'containerInfo' in input ? input.containerInfo : undefined
      child.key = 'key' in input && typeof input.key === 'string' ? input.key : null
      return
    }
    if (Array.isArray(input) || iterable(input)) {
      child.tag = Fragment
      child.type = FragmentType
      return
    }
    throw new Error('Invalid React child')
  }
  if (
    typeof input === 'string' ||
    typeof input === 'number' ||
    typeof input === 'bigint'
  ) {
    child.tag = Text
    child.type = null
    child.input = typeof input === 'string' ? input : String(input)
    return
  }
  throw new Error('Invalid React child')
}

function iterable(value: unknown): value is Iterable<unknown> {
  return object(value) && typeof readGetter(value, Symbol.iterator) === 'function'
}

function contextLink(scope: Scope | null, context: object): Scope | null {
  for (let link = scope; link; link = link.parent)
    if (link.context === context) return link
  return null
}

function readContext(scope: Scope | null, context: object): unknown {
  const link = contextLink(scope, context)
  return link ? link.value : defaultContextValue(context)
}

function sameContextValues(scope: Scope | null, reads: FunctionState['contexts']) {
  for (const { context, value } of reads) {
    if (!Object.is(readContext(scope, context), value)) return false
  }
  return true
}

function subscribeContext(scope: Scope | null, context: object, owner: Owner): unknown {
  const link = contextLink(scope, context)
  if (!link) return defaultContextValue(context)
  if (!link.subscribers.has(owner)) {
    link.subscribers.add(owner)
    ;(owner.subscriptions ??= []).push(link.subscribers)
  }
  return link.value
}

function isEffect(hook: Hook): hook is Effect {
  return hook.kind === 'insertion' || hook.kind === 'layout' || hook.kind === 'passive'
}

function settledHooks(previous: Hook[], next: Hook[]): boolean {
  if (previous.length !== next.length) return false
  for (let index = 0; index < next.length; index++) {
    const before = previous[index]!
    const after = next[index]!
    if (after.kind === 'state' && before.kind === 'state') {
      if (!Object.is(before.value.state, after.value.state)) return false
    } else if (after.kind === 'deferred' && before.kind === 'deferred') {
      if (!Object.is(before.value, after.value)) return false
    } else if (after.kind === 'store' && before.kind === 'store') {
      if (!Object.is(before.value, after.value)) return false
    }
  }
  return true
}

function sameProps(previous: Props, next: Props, ignoreChildren = false): boolean {
  if (previous === next) return true
  const prevKeys = Object.keys(previous)
  const nextKeys = Object.keys(next)
  const prevLen = prevKeys.length
  const nextLen = nextKeys.length
  if (!ignoreChildren && prevLen !== nextLen) return false
  let count = 0
  for (let index = 0; index < prevLen; index++) {
    const key = prevKeys[index]!
    if (ignoreChildren && key === 'children') continue
    const a = previous[key]
    const b = next[key]
    if (
      a === b ? a === 0 && typeof b === 'number' && 1 / a !== 1 / b : a === a || b === b
    )
      return false
    if (!Object.hasOwn(next, key)) return false
    count++
  }
  if (!ignoreChildren) return true
  return count === nextLen - (Object.hasOwn(next, 'children') ? 1 : 0)
}

function hidesHostChildren<I, C, H>(parent: Fiber<I, C, H>): boolean {
  if (parent.tag === Portal) return !!(parent.flags & Hidden)
  if (parent.tag === Host) return false
  return (
    !!(parent.flags & HostHidden) ||
    (parent.tag === Activity && parent.props.mode === 'hidden')
  )
}

function alternate<I, C, H>(previous: Fiber<I, C, H>): Fiber<I, C, H> {
  const next =
    previous.alternate ??
    new Fiber(
      previous.tag,
      previous.type,
      previous.key,
      previous.input,
      previous.props,
      previous.parent,
      previous.container,
      previous.hostContext,
      previous.owner,
    )
  next.alternate = previous
  previous.alternate = next
  next.owner = previous.owner
  next.child = previous.child
  next.instance = previous.instance
  next.detach = previous.detach
  next.functionState = previous.functionState
  next.output = previous.output
  next.flags =
    previous.flags & ~(Placement | Unchanged | HostPropsChanged | InitialChildrenPrepared)
  next.classState = previous.classState
  return next
}

function createOwner(parent: Owner | null): Owner {
  return {
    parent,
    lane: 0,
    childLanes: 0,
    mounted: false,
    hidden: false,
    subscriptions: null,
    pendingStateUpdates: 0,
  }
}

function ensureHostOwner<I, C, H>(fiber: Fiber<I, C, H>) {
  let ancestor = fiber.parent
  if (!ancestor || ancestor.owner !== leafOwner) {
    fiber.owner = createOwner(ancestor?.owner ?? null)
    return
  }
  const hosts = [fiber]
  while (ancestor && ancestor.owner === leafOwner) {
    hosts.push(ancestor)
    ancestor = ancestor.parent
  }
  let owner = ancestor?.owner ?? null
  for (let i = hosts.length - 1; i >= 0; i--) {
    owner = createOwner(owner)
    hosts[i]!.owner = owner
  }
}

function capturedError<I, C, H>(
  failed: Fiber<I, C, H>,
  boundary: Fiber<I, C, H>,
  error: unknown,
): CapturedError {
  let componentStack = ''
  for (
    let node: Fiber<I, C, H> | null = failed;
    node && node !== boundary;
    node = node.parent
  )
    if (typeof node.type === 'function')
      componentStack += '\n    at ' + (node.type.name || 'Anonymous')
  return { error, componentStack }
}

function componentName(type: unknown): string | undefined {
  if (object(type) || typeof type === 'function') {
    if ('displayName' in type && typeof type.displayName === 'string')
      return type.displayName
    if (typeof type === 'function') return type.name || undefined
    if (reactType(type) === ForwardRefType && 'render' in type)
      return componentName(type.render)
  }
  return typeof type === 'string' ? type : undefined
}

function describeValue(value: unknown): string {
  if (value === null || value === undefined) return String(value)
  if (typeof value === 'function') return `a function`
  if (typeof value !== 'object') return `${typeof value} ${JSON.stringify(value)}`
  const marker = reactType(value)
  if (typeof marker === 'symbol') return `an object of ${marker.description}`
  const keys = Object.keys(value).slice(0, 6)
  return keys.length ? `an object with keys ${keys.join(', ')}` : 'an empty object'
}

// what a dev build of React says for the same mistake, in every build: the bad
// value, the component whose render returned it and where it sits
function invalidElementType<I, C, H>(type: unknown, fiber: Fiber<I, C, H>): string {
  const path: string[] = []
  let owner: string | undefined
  for (let node = fiber.parent; node && path.length < 12; node = node.parent) {
    const name = typeof node.type === 'string' ? undefined : componentName(node.type)
    if (!name) continue
    owner ??= name
    path.unshift(name)
  }
  return (
    `Element type is invalid: expected a string (for host elements) or a component, but got ${describeValue(type)}.` +
    (owner ? ` Check the render method of ${owner}.` : '') +
    (path.length ? `\n  at ${path.join(' > ')}` : '') +
    (type === undefined
      ? '\nThe component was probably imported or read from a namespace that no longer exports it.'
      : '')
  )
}

type FunctionView =
  | ((props: Props) => unknown)
  | { render(props: Props, ref: unknown): unknown }

function renderableComponent(type: unknown): type is FunctionView {
  return (
    typeof type === 'function' ||
    (reactType(type) === ForwardRefType &&
      object(type) &&
      typeof type.render === 'function')
  )
}

function renderComponent(type: FunctionView, props: Props): unknown {
  if (typeof type === 'function') return type(props)
  if (!Object.hasOwn(props, 'ref')) return type.render(props, null)
  const { ref, ...withoutRef } = props
  return type.render(withoutRef, ref ?? null)
}

type DefaultUpdateSchedule = 'concurrent' | ((callback: () => void) => void)

export type RuntimeOptions<I, C> = {
  scheduler: RuntimeScheduler
  hasEventPriority?: () => boolean
  hasReactDOMPriority?: () => boolean
  concurrentStoreUpdates?: boolean
  diagnostics?: RenderDiagnostics<I, C>
  identifierPrefix?: string
  onCaughtError?: (error: unknown) => void
  onUncaughtError?: (error: unknown) => void
  refreshFamily?: RefreshRuntime['getFamilyByType']
}

export function createRenderer<I, C, H>(
  host: MutationHost<I, C, H>,
  options: RuntimeOptions<I, C>,
) {
  const rootsWithUrgentWork = new Set<RuntimeRoot<I, C, H>>()
  let frameUrgentWork: Uint8Array | undefined
  const classes = new WeakMap<object, Fiber<I, C, H>>()
  let microtask = false
  let flushing = false
  let syncDepth = 0
  const inFlushSync = () => syncDepth !== 0 || !!options.hasReactDOMPriority?.()

  function flushUrgent(): true | undefined {
    if (flushing || !rootsWithUrgentWork.size) return
    // react-dom restores the enclosing transition before calling the dispatcher
    const internals = getInternals()
    const transition = internals.T
    internals.T = null
    flushing = true
    try {
      while (rootsWithUrgentWork.size) {
        for (const root of rootsWithUrgentWork) {
          rootsWithUrgentWork.delete(root)
          root.flushUrgent()
        }
      }
      return true
    } finally {
      flushing = false
      internals.T = transition
      if (rootsWithUrgentWork.size) scheduleUrgentFlush()
      else if (frameUrgentWork) frameUrgentWork[0] = 1
    }
  }

  function flushUrgentMicrotask() {
    microtask = false
    flushUrgent()
  }

  function scheduleUrgentFlush() {
    if (microtask) return
    microtask = true
    queueMicrotask(flushUrgentMicrotask)
  }

  function enqueueUrgent(root: RuntimeRoot<I, C, H>) {
    rootsWithUrgentWork.add(root)
    if (frameUrgentWork) frameUrgentWork[0] = 2
    if (!flushing && syncDepth === 0) scheduleUrgentFlush()
  }

  return {
    createRoot: (
      container: C,
      hydration: HydrationHost<I, C, H> | null = null,
      defaultUpdateSchedule?: DefaultUpdateSchedule,
    ) =>
      new RuntimeRoot(
        host,
        container,
        options,
        enqueueUrgent,
        classes,
        hydration,
        inFlushSync,
        defaultUpdateSchedule,
      ),
    findHostInstance(component: unknown): I | null | undefined {
      const fiber = object(component) ? classes.get(component) : undefined
      if (fiber) return firstHost(fiber.child)
    },
    shareUrgentWork(state: Uint8Array) {
      frameUrgentWork = state
      state[0] = rootsWithUrgentWork.size ? 2 : 1
    },
    flushSyncWork: flushUrgent,
    flushSync<T>(work: () => T): T {
      const internals = getInternals()
      const transition = internals.T
      internals.T = null
      syncDepth++
      try {
        return work()
      } finally {
        syncDepth--
        internals.T = transition
        flushUrgent()
      }
    },
    createPortal(children: ReactNode, containerInfo: C, key?: string): ReactPortal {
      const portal = {
        $$typeof: PortalType,
        type: 'portal',
        props: null,
        key: key ?? null,
        children,
        containerInfo,
      }
      return portal
    },
  }
}

class RuntimeRoot<I, C, H> {
  #current: Fiber<I, C, H>
  #work: Pass<I, C, H> | null = null
  #passId = 0
  #checkpoints?: WeakMap<Fiber<I, C, H>, Checkpoint>
  #update = createQueue<unknown, unknown>(null)
  #lanes = 0
  #passive: PassiveEffect<I, C, H>[] = []
  #passiveIndex = 0
  #drainingPassive = false
  #passiveTask: (() => void) | null = null
  #nested = 0
  #cancel: (() => void) | null = null
  #performing = false
  #listPreparationOnly = false
  #unseenOnly = false
  // the measured display interval and where host preparation stops in the current frame
  #lastFrameTime = -Infinity
  #frameInterval = 0
  #frameEnd = 0
  #sliceEnd = 0
  #invalidated = false
  #usesPortals = false
  #commitErrors: Map<Owner, CapturedError> | null = null
  #waiting = new WeakMap<PromiseLike<unknown>, Map<Owner, number>>()
  #refreshTypes?: WeakMap<Owner, unknown>
  #refreshing?: WeakSet<Owner>
  #causes?: WeakMap<Owner, Partial<Record<Lane | typeof Held, RenderCause>>>
  #inLayoutEffect = false
  #defaultFramePending = false
  #journalCauses = laneRecord()
  #journalScheduledAt = laneRecord()
  readonly #changedStores?: Set<Owner>
  // readers already retried once for a stale store read
  readonly #storeRetries = new WeakSet<Owner>()
  // the lane whose last render went stale before it could commit
  #staleLane: Lane | 0 = 0
  // what came in the lane of the render under way
  #held: {
    owner: Owner
    lane: Lane
    update: Update<unknown> | null
    listPreparation: boolean
    unseen: boolean
  }[] = []
  // whether a transition waited for the last default or store render, so the next waits for it
  #transitionNext = false
  // how many renders of a lane newer work dropped, less those that finished since, and when the
  // last of either ended. renders nobody sees count for neither
  readonly #drops = laneRecord()
  readonly #endedAt = laneRecord()
  // what the turn under way has worked on, and how much more of it a render dropped before may
  #worked = 0
  #overtime = -1
  // whether changed stores wait for a frame to render with, or for react's turn now that it came
  #storeFrame: 'waiting' | 'due' | null = null
  #hasSnapshotClasses = false

  constructor(
    private host: MutationHost<I, C, H>,
    container: C,
    private options: RuntimeOptions<I, C>,
    private enqueueUrgent: (root: RuntimeRoot<I, C, H>) => void,
    private classes: WeakMap<object, Fiber<I, C, H>>,
    private hydration: HydrationHost<I, C, H> | null,
    private inFlushSync: () => boolean,
    private defaultUpdateSchedule?: DefaultUpdateSchedule,
  ) {
    this.#current = new Fiber<I, C, H>(
      Root,
      null,
      null,
      null,
      emptyProps,
      null,
      container,
      host.getRootHostContext(container),
    )
    this.#current.owner.mounted = true
    if (options.concurrentStoreUpdates) this.#changedStores = new Set()
    this.#hookFrame = {
      owner: leafOwner,
      previous: emptyHooks,
      hooks: emptyHooks,
      contexts: null,
      lane: Urgent,
      hydrating: false,
      read: this.#readForHooks,
      schedule: this.#schedule,
      refreshStore: this.#changedStores ? this.#refreshStore : undefined,
      priority: this.#priority,
      id: this.#idForHooks,
      verify: this.#verifyForHooks,
      index: 0,
      effects: false,
      rerender: false,
      retry: false,
      phaseUpdates: null,
    }
  }

  #priority = (): Lane => {
    if (getInternals().T) return Transition
    return this.defaultUpdateSchedule &&
      !this.inFlushSync() &&
      commitDepth === 0 &&
      !isInputActive() &&
      !this.options.hasEventPriority?.()
      ? Default
      : Urgent
  }

  #refreshStore = (owner: Owner) => {
    const changed = this.#changedStores
    if (!owner.mounted || owner.hidden || !changed) return
    changed.add(owner)
    // a layout effect can notify readers mounted in another root.
    if (this.inFlushSync() || commitDepth > 0 || isInputActive()) {
      this.#schedule(owner, Urgent, 'useSyncExternalStore')
    } else if (!this.#storeFrame) {
      this.#storeFrame = 'waiting'
      const withFrame =
        typeof this.defaultUpdateSchedule === 'function'
          ? this.defaultUpdateSchedule
          : requestAnimationFrame
      withFrame(() => {
        this.#storeFrame = 'due'
        this.#scheduleConcurrent()
      })
    }
  }

  #scheduleStores(lane: typeof Store | typeof Default) {
    const changed = this.#changedStores
    if (!changed) return
    for (const owner of changed) {
      if (owner.mounted && !owner.hidden)
        this.#schedule(owner, lane, 'useSyncExternalStore')
      else changed.delete(owner)
    }
  }

  #repairStoreReads(pass: Pass<I, C, H>): boolean {
    const changed = this.#changedStores
    const snapshots = pass.snapshots
    if (!changed?.size || !snapshots?.length) return false

    // different selectors of the same store need not share a getter or subscription.
    let readers: Set<Owner> | undefined
    let repeat = false
    for (const owner of changed) {
      if (!owner.mounted || owner.hidden || owner.lane & pass.lane) continue
      if (!readers) {
        if (
          !snapshots.some(
            ({ owner, value, committed }) =>
              !owner.mounted || !Object.is(value, committed),
          )
        )
          return false
        readers = new Set()
        for (const snapshot of snapshots) readers.add(snapshot.owner)
      }
      if (readers.has(owner)) continue
      this.#schedule(owner, pass.lane, 'useSyncExternalStore', null, 'store consistency')
      repeat = true
    }
    return repeat
  }

  // hook plumbing shared by every render on this root; the scratch fields name
  // the rendering fiber, which cannot change mid-render (same-root work is
  // guarded by `performing`, other roots have their own fields).
  readonly #hookFrame: RenderHooks
  #hookScope: Scope | null = null
  #hookPass: Pass<I, C, H> | null = null
  #hookTree: TreeId | null = null
  #hookLocalId = 0
  #spareHooks: Hook[] | null = null
  #readForHooks = (context: object): unknown =>
    subscribeContext(this.#hookScope, context, this.#hookFrame.owner)
  #verifyForHooks = (
    getSnapshot: () => unknown,
    value: unknown,
    committed: unknown,
  ): void => {
    const pass = this.#hookPass!
    ;(pass.snapshots ??= []).push({
      owner: this.#hookFrame.owner,
      getSnapshot,
      value,
      committed,
    })
  }
  #idForHooks = (): string => {
    const prefix = this.options.identifierPrefix ?? ''
    const treeId = this.#hookTree
    if (!treeId) return `_${prefix}r_${(nextClientId++).toString(32)}_`
    const index = this.#hookLocalId++
    const suffix = index ? 'H' + index.toString(32) : ''
    return `_${prefix}R_${treeId.bits.toString(32)}${treeId.overflow}${suffix}_`
  }

  render(children: ReactNode): void {
    const lane = getInternals().T ? Transition : Urgent
    const update: Update<ReactNode> = { lane, value: children }
    this.#update.queue.pending.push(update)
    this.#schedule(this.#current.owner, lane, null, update, 'root.render')
  }

  refresh(update: RefreshUpdate): boolean {
    const familyOf = this.options.refreshFamily
    if (!familyOf) return true
    const owners: Owner[] = []
    let stale = false
    this.#visitSubtree(this.#current, (fiber) => {
      if (fiber.tag !== Component || stale) return
      const family = familyOf(fiber.type)
      const rendered = familyOf(this.#refreshTypes?.get(fiber.owner))
      if (
        (family && update.staleFamilies.has(family)) ||
        (rendered && update.staleFamilies.has(rendered))
      )
        stale = true
      else if (
        (family && update.updatedFamilies.has(family)) ||
        (rendered && update.updatedFamilies.has(rendered))
      )
        owners.push(fiber.owner)
    })
    if (stale) return false
    if (!owners.length) return true
    const refreshing = (this.#refreshing ??= new WeakSet())
    for (const owner of owners) {
      refreshing.add(owner)
      this.#schedule(owner, Urgent)
    }
    return true
  }

  componentNames() {
    if (process.env.ONE_VERIFY_COMPONENTS !== 'true') return
    const names = new Map<I, string>()
    this.#visitSubtree(this.#current, (fiber) => {
      if (fiber.tag !== Host || fiber.instance === null) return
      for (let parent = fiber.parent; parent; parent = parent.parent) {
        if (parent.tag !== Component) continue
        const name = componentName(parent.type)
        if (name) {
          names.set(fiber.instance, name)
          break
        }
      }
    })
    return names
  }

  flushEffects = (): boolean => this.#drainPassive(false)

  #runPassive: Work = (timedOut) => {
    this.#passiveTask = null
    this.#drainPassive(!timedOut)
    if (this.#passive.length && !this.#passiveTask)
      this.#passiveTask = this.options.scheduler.schedule(this.#runPassive)
  }

  #drainPassive(canYield: boolean): boolean {
    if (!this.#passive.length || this.#drainingPassive) return false
    if (this.#passiveTask) {
      this.#passiveTask()
      this.#passiveTask = null
    }
    this.#drainingPassive = true
    workDepth++
    try {
      while (this.#passiveIndex < this.#passive.length) {
        const { fiber, work } = this.#passive[this.#passiveIndex++]!
        if (typeof work === 'function') this.#invokeCommit(fiber, work)
        else this.#runEffect(fiber, work)
        if (canYield && this.options.scheduler.shouldYield(true)) break
      }
    } finally {
      if (this.#passiveIndex === this.#passive.length) {
        this.#passive.length = 0
        this.#passiveIndex = 0
      }
      this.#drainingPassive = false
      workDepth--
      // a flushSync inside an effect can request a render before its cleanup is installed.
      if (!this.#performing && this.#lanes & Urgent) this.enqueueUrgent(this)
    }
    return true
  }

  #schedule = (
    owner: Owner,
    lane: Lane,
    hook: RenderHook | null = null,
    update: Update<unknown> | null = null,
    trigger?: RenderTrigger,
    unseen = owner.hidden || preparingListRows,
  ): void => {
    if (lane === Urgent && this.#nested > 50) {
      this.#nested = 0
      throw new Error('Maximum update depth exceeded')
    }
    const pass = this.#work
    const joins = pass !== null && pass.lane === lane
    const held = joins && this.#holds(pass, owner, unseen)
    const causeLane = held ? Held : lane
    const journal = globalThis.__oneJournalReactPass
    if (
      journal ||
      (process.env.NODE_ENV === 'development' &&
        lane === Urgent &&
        globalThis.__oneDevJournalSyncPass)
    ) {
      const causes = this.#journalCauses[causeLane]
      if (journal && !causes) this.#journalScheduledAt[causeLane] = performance.now()
      let source =
        hook === 'useSyncExternalStore'
          ? 1
          : hook === 'useState'
            ? 2
            : hook === 'useReducer'
              ? 4
              : trigger === 'root.render'
                ? 8
                : 16
      if (trigger === 'store consistency') source |= 32
      if (isInputActive()) source |= 64
      if (this.inFlushSync()) source |= 128
      if (this.#inLayoutEffect) source |= 256
      this.#journalCauses[causeLane] = causes | source
    }
    const diagnostics = this.options.diagnostics
    if (diagnostics?.active()) {
      const causes = (this.#causes ??= new WeakMap())
      let pending = causes.get(owner)
      if (!pending) causes.set(owner, (pending = {}))
      const sync = lane === Urgent && this.inFlushSync()
      const layout = lane === Urgent && this.#inLayoutEffect
      pending[causeLane] = {
        hook,
        trigger:
          trigger ??
          (sync
            ? 'flushSync'
            : layout
              ? 'useLayoutEffect'
              : isInputActive()
                ? 'input'
                : 'update'),
        interaction: diagnostics.interactionActive(this.#current.container),
      }
    }
    if (held) {
      if (update) update.lane = Held
      this.#held.push({ owner, lane, update, listPreparation: preparingListRows, unseen })
      return
    }
    this.#mark(owner, lane)
    if (
      lane === Default &&
      !(this.#lanes & Default) &&
      typeof this.defaultUpdateSchedule === 'function'
    ) {
      if (!this.#defaultFramePending) {
        this.#defaultFramePending = true
        this.defaultUpdateSchedule(this.#endDefaultWait)
      }
      return
    }
    this.#addLane(lane, preparingListRows, unseen)
    if (joins) this.#invalidated = true
    if (lane === Urgent) this.enqueueUrgent(this)
    else this.#scheduleConcurrent()
  }

  #mark(owner: Owner, lane: Lane) {
    owner.lane |= lane
    for (
      let parent = owner.parent;
      parent && !(parent.childLanes & lane);
      parent = parent.parent
    )
      parent.childLanes |= lane
  }

  #addLane(lane: Lane, listPreparation: boolean, unseen: boolean) {
    const begins = !(this.#lanes & lane)
    // a lane that holds only what nobody sees is at rest too
    const rests = begins || (lane === Transition && this.#unseenOnly)
    if (
      rests &&
      this.#drops[lane] &&
      performance.now() - this.#endedAt[lane] > laneRestMs
    )
      this.#drops[lane] = 0
    if (lane === Transition && rests) {
      this.#listPreparationOnly = listPreparation && (begins || this.#listPreparationOnly)
      this.#unseenOnly = unseen
    }
    this.#lanes |= lane
  }

  // as in react, an update waits for the render of its lane under way, but for a promise that
  // render gave up on. a render nobody sees holds back only what nobody sees
  #holds({ lane, unseen, captures }: Pass<I, C, H>, owner: Owner, joinsUnseen: boolean) {
    return (
      !this.#invalidated &&
      (lane === Default || (lane === Transition && (joinsUnseen || !unseen))) &&
      captures?.get(owner)?.kind !== 'suspend'
    )
  }

  // hands what waited for a render to the next one of its lane
  #release() {
    const held = this.#held
    const lane = held[0]?.lane
    if (!lane) return
    this.#held = []
    const journalCauses = this.#journalCauses
    if (journalCauses[Held]) {
      if (!journalCauses[lane])
        this.#journalScheduledAt[lane] = this.#journalScheduledAt[Held]
      journalCauses[lane] |= journalCauses[Held]
      journalCauses[Held] = 0
    }
    for (const { owner, update, listPreparation, unseen } of held) {
      if (update) update.lane = lane
      const causes = this.#causes?.get(owner)
      if (causes?.[Held]) {
        causes[lane] = causes[Held]
        delete causes[Held]
      }
      this.#mark(owner, lane)
      this.#addLane(lane, listPreparation, unseen)
    }
    this.#scheduleConcurrent()
  }

  #drop(pass: Pass<I, C, H>) {
    const { lane, unseen } = pass
    this.#discardDetachedTrees(pass)
    this.#work = null
    if (!unseen) {
      this.#drops[lane]++
      this.#endedAt[lane] = performance.now()
    }
    this.#release()
  }

  #endDefaultWait = () => {
    if (!this.#defaultFramePending) return
    this.#defaultFramePending = false
    this.#addLane(Default, false, false)
    this.#scheduleConcurrent()
  }

  #scheduleConcurrent() {
    this.#cancel ??= this.options.scheduler.schedule(this.#runConcurrent)
  }

  // mark visible context readers in the running pass and let activity render hidden readers later.
  #propagate(subscribers: Set<Owner>, pass: Pass<I, C, H>) {
    const { lane } = pass
    for (const owner of subscribers) {
      if (!owner.mounted) {
        subscribers.delete(owner)
        continue
      }
      if (owner.hidden && lane !== Transition) {
        this.#schedule(owner, Transition, 'useContext', null, 'context')
        continue
      }
      if (pass.trace) (pass.trace.contextReaders ??= new WeakSet()).add(owner)
      this.#mark(owner, lane)
    }
  }

  flushUrgent(): void {
    if (!(this.#lanes & Urgent) || this.#performing || this.#drainingPassive) return
    try {
      this.#run(Urgent, true)
    } catch (error) {
      if (this.#lanes & Urgent) this.enqueueUrgent(this)
      throw error
    }
  }

  // as in react, a default update does not interrupt a transition, but for one nobody sees
  #transitionFirst(): boolean {
    const pass = this.#work
    return (
      this.#transitionNext ||
      (pass?.lane === Transition && !pass.unseen && !this.#invalidated)
    )
  }

  #nextLane(): Lane | 0 {
    const lanes = this.#lanes
    if (lanes & Store) return Store
    if (lanes & Default && !(lanes & Transition && this.#transitionFirst()))
      return Default
    return lanes & Transition ? Transition : 0
  }

  // changed stores wait for a store render under way, which checks them at its end, for a default
  // render that begins now, which takes them along, and for a transition whose turn it is
  #storesWait(): boolean {
    const underWay = this.#work?.lane
    const next = this.#nextLane()
    return (
      underWay === Store ||
      (next === Default && underWay !== Default) ||
      (next === Transition && this.#transitionNext)
    )
  }

  // whether the root needs another turn, but for one that the frame it waits for brings
  #goesOn(): boolean {
    if (this.#storeFrame === 'due') return true
    const next = this.#nextLane()
    const pass = this.#work
    return next !== 0 && !(pass?.framePending && pass.lane === next && !this.#invalidated)
  }

  // a render that begins behind another, or behind an error, gets the scheduler's time anew
  #endTask() {
    this.#cancel = null
    if (this.#goesOn()) this.#scheduleConcurrent()
  }

  #runConcurrent: Work = (timedOut) => {
    let committed: Fiber<I, C, H>
    try {
      if (this.#lanes & Urgent) this.flushUrgent()
      // a default update waiting for its frame goes now, so a transition neither passes it nor waits
      if (this.#lanes & Transition && !this.#unseenOnly && !this.#transitionFirst())
        this.#endDefaultWait()
      if (this.#storeFrame === 'due' && !this.#storesWait()) {
        this.#storeFrame = null
        this.#scheduleStores(Store)
      }
      committed = this.#current
      const lane = this.#nextLane()
      if (lane) this.#run(lane, timedOut)
    } catch (error) {
      this.#endTask()
      throw error
    }
    if (this.#current === committed && this.#goesOn()) return this.#runConcurrent
    this.#endTask()
  }

  // each time newer work dropped a render the next does twice as much in a turn, so one finishes
  #turnEnds(drops: number, ranAppCode: boolean): boolean {
    const { scheduler } = this.options
    if (drops === 0) return scheduler.shouldYield(ranAppCode)
    this.#worked++
    if (this.#overtime > 0) {
      this.#overtime--
      return false
    }
    if (!scheduler.shouldYield(ranAppCode)) return false
    if (this.#overtime < 0) this.#overtime = this.#worked * (2 ** drops - 1)
    return this.#overtime === 0
  }

  // every budget cutoff resumes on a display frame (specs/one/react-frame-budget.md)
  #yieldFrame(pass: Pass<I, C, H>, elapsed: number) {
    if (pass.timing) {
      pass.timing.renderMs += elapsed
      pass.timing.yields++
    }
    pass.framePending = true
    requestAnimationFrame((frameTime) => {
      // a late callback can run just before the next one. measure the display clock.
      const gap = frameTime - this.#lastFrameTime
      if (gap > minFrameIntervalMs) {
        this.#lastFrameTime = frameTime
        if (gap <= maxFrameIntervalMs)
          this.#frameInterval = Math.min(this.#frameInterval || gap, gap)
        this.#frameEnd =
          this.#frameInterval && performance.now() + this.#frameInterval - frameMarginMs
        this.#sliceEnd = 0
      }
      pass.framePending = false
      if (this.#lanes & (Store | Default | Transition)) this.#scheduleConcurrent()
    })
  }

  #run(lane: Lane, timedOut: boolean) {
    if (this.#performing) return
    this.#performing = true
    workDepth++
    try {
      this.#drainPassive(lane !== Urgent)
      if (!this.#passive.length) this.#renderLane(lane, timedOut)
    } finally {
      this.#performing = false
      workDepth--
    }
  }

  #renderLane(lane: Lane, timedOut: boolean) {
    // a store can change on every gap between slices, so a render that went stale reruns
    // whole and commits, as react's sync rerender does
    const settle = lane !== Urgent && this.#staleLane === lane
    if (settle) timedOut = true
    let pass = this.#work
    try {
      if (pass && (pass.lane !== lane || this.#invalidated)) {
        this.#drop(pass)
        pass = null
      }
      const journal = globalThis.__oneJournalReactPass
      const listPreparation =
        lane === Transition && this.#listPreparationOnly && !timedOut
      const devJournal =
        process.env.NODE_ENV === 'development' && lane === Urgent
          ? globalThis.__oneDevJournalSyncPass
          : undefined
      const recordPass = journal || devJournal
      const prepareInitialHosts =
        lane === Transition &&
        !settle &&
        this.host.prepareInitialInstance &&
        (!this.#listPreparationOnly || this.host.prepareDetachedTree)
      const sliceStart =
        recordPass || listPreparation || prepareInitialHosts ? performance.now() : 0
      if (!pass) {
        if (lane === Transition) this.#transitionNext = false
        // include pending store readers before new children read their snapshots,
        // so consistency checks don't have to restart the whole default render.
        if (lane === Default && this.#storeFrame) {
          if (this.#storeFrame === 'due') this.#storeFrame = null
          this.#scheduleStores(Default)
        }
        const current = this.#current
        const root = alternate(current)
        root.parent = null
        root.sibling = null
        const update = updateQueue(this.#update, lane, (_, children) => children)
        const trace = this.options.diagnostics?.active()
          ? { renders: new Map<Fiber<I, C, H>, ComponentRender>() }
          : null
        if (!trace) this.#causes = undefined
        pass = {
          id: ++this.#passId,
          lane,
          unseen: lane === Transition && this.#unseenOnly,
          framePending: false,
          root,
          update,
          cursor: root,
          completing: false,
          timing: recordPass ? { renderMs: 0, yields: 0, component: '' } : null,
          completed: [],
          deleted: [],
          placements: null,
          retiredParents: null,
          snapshots: null,
          captures: null,
          frozen: null,
          trace,
          hydration: this.hydration ? { host: this.hydration, paths: new Map() } : null,
          description: {
            tag: Text,
            input: null,
            type: null,
            key: null,
            props: emptyProps,
          },
        }
        this.#work = pass
        this.#invalidated = false
      }

      if (pass.framePending && (listPreparation || prepareInitialHosts)) return
      const drops = pass.unseen ? 0 : this.#drops[lane]
      this.#worked = 0
      this.#overtime = -1
      // a frame's first turn fixes where host preparation stops for that frame.
      if (prepareInitialHosts && !listPreparation && this.#sliceEnd <= sliceStart)
        this.#sliceEnd =
          sliceStart +
          Math.max(this.#frameEnd - sliceStart, initialHostBudgetMs) * 2 ** drops
      const hostSliceEnd = listPreparation
        ? sliceStart + initialHostBudgetMs
        : this.#sliceEnd
      const renderedThisTurn = pass.cursor !== null
      let visits = 0
      let ranAppCode = false
      while (pass.cursor) {
        if (
          lane !== Urgent &&
          !timedOut &&
          (this.#lanes & Urgent || this.#turnEnds(drops, ranAppCode))
        ) {
          if (pass.timing) {
            pass.timing.renderMs += performance.now() - sliceStart
            pass.timing.yields++
          }
          return
        }
        if ((listPreparation || prepareInitialHosts) && (++visits & 7) === 0) {
          const now = performance.now()
          if (now > (listPreparation ? sliceStart + listRenderBudgetMs : hostSliceEnd)) {
            this.#yieldFrame(pass, now - sliceStart)
            return
          }
        }
        const cursor = pass.cursor
        ranAppCode = false
        if (!pass.completing) {
          const previous = cursor.alternate
          if (
            (cursor.tag === Host ||
              cursor.tag === Fragment ||
              cursor.tag === Component) &&
            previous?.owner.mounted &&
            previous.input === cursor.input &&
            !((previous.flags ^ cursor.flags) & Visibility) &&
            !cursor.classState &&
            !(cursor.owner.lane & lane)
          ) {
            if (cursor.owner.childLanes & lane && previous.child) {
              cursor.flags |= Unchanged
              cursor.childScope = cursor.scope
              this.#cloneChildren(cursor, previous.child)
              pass.cursor = cursor.child
              continue
            }
            pass.cursor = cursor.sibling ?? cursor.parent
            pass.completing = !cursor.sibling
            continue
          }
          ranAppCode = cursor.tag === Component || cursor.tag === Consumer
          let descend: boolean
          try {
            descend = this.#begin(pass, cursor)
          } catch (error) {
            if (this.#capture(pass, cursor, error)) continue
            throw error
          }
          if (descend && cursor.child) {
            pass.cursor = cursor.child
            continue
          }
        }
        if (
          cursor.owner !== leafOwner ||
          !cursor.alternate ||
          cursor.instance === null ||
          pass.hydration !== null ||
          (cursor.tag === Host
            ? !!(
                cursor.flags & HostPropsChanged ||
                (cursor.alternate.flags ^ cursor.flags) & (DirectText | Visibility) ||
                cursor.alternate.props.ref !== cursor.props.ref ||
                (cursor.props.ref != null && !cursor.detach)
              )
            : cursor.tag === Text
              ? cursor.alternate.input !== cursor.input ||
                !!((cursor.alternate.flags ^ cursor.flags) & Visibility)
              : true)
        )
          pass.completed.push(cursor)
        if (cursor.sibling) {
          pass.cursor = cursor.sibling
          pass.completing = false
        } else {
          pass.cursor = cursor.parent
          pass.completing = true
        }
      }
      if (lane !== Urgent && this.#lanes & Urgent) return
      if (listPreparation && this.#listPreparationOnly && renderedThisTurn) {
        const elapsed = performance.now() - sliceStart
        if (elapsed > renderCommitBudgetMs) {
          this.#yieldFrame(pass, elapsed)
          return
        }
      }
      if (prepareInitialHosts && !pass.hydration && pass.initialHosts !== null) {
        const prepare = (pass.initialHosts ??= this.#prepareInitialHosts(
          pass,
          this.#listPreparationOnly,
        ))
        let preparedNative = false
        while (
          !(this.#lanes & Urgent) &&
          (timedOut || !this.#turnEnds(drops, false)) &&
          performance.now() < hostSliceEnd
        ) {
          const step = prepare.next()
          if (step.done) {
            pass.initialHosts = null
            break
          }
          if (step.value === 'native') {
            preparedNative = true
            if (listPreparation && performance.now() - sliceStart > renderCommitBudgetMs)
              break
          }
        }
        const elapsed = performance.now() - sliceStart
        // the commit gets a frame of its own, unless newer work keeps coming before it
        const commitsApart =
          drops < 2 &&
          (preparedNative ||
            (pass.detachedTrees?.length && elapsed > renderCommitBudgetMs))
        if (pass.initialHosts || commitsApart) {
          this.#yieldFrame(pass, elapsed)
          return
        }
      }
      if (this.#invalidated) {
        this.#drop(pass)
        return
      }
      this.#work = null
      this.#lanes &= ~lane
      if (this.#repairStoreReads(pass)) {
        this.#drop(pass)
        return
      }
      let stale = false
      if (pass.snapshots && !settle)
        for (const snapshot of pass.snapshots) {
          if (!matchesExternalSnapshot(snapshot.getSnapshot, snapshot.value)) {
            stale = true
            break
          }
        }
      let retryInLane = false
      if (stale) {
        for (const snapshot of pass.snapshots!) {
          if (
            !matchesExternalSnapshot(snapshot.getSnapshot, snapshot.value) ||
            !matchesExternalSnapshot(snapshot.getSnapshot, snapshot.committed)
          ) {
            // a getSnapshot may answer differently outside render (valtio keeps the
            // committed snapshot until a layout effect), so a reader still stale after
            // one retry gets an urgent pass that commits, as React's sync rerender does
            const retry = !!this.#changedStores && !this.#storeRetries.has(snapshot.owner)
            if (retry) this.#storeRetries.add(snapshot.owner)
            retryInLane ||= retry
            this.#schedule(
              snapshot.owner,
              retry ? lane : Urgent,
              'useSyncExternalStore',
              null,
              'store consistency',
            )
          }
        }
      }
      if (stale && (lane !== Urgent || retryInLane)) {
        if (lane !== Urgent) {
          this.#lanes |= lane
          this.#staleLane = lane
        }
        this.#drop(pass)
        return
      }
      if (pass.hydration) {
        const { host } = pass.hydration
        this.hydration = null
        if (
          !this.#adoptChildren(
            host,
            pass.root,
            host.firstInContainer(pass.root.container),
          )
        ) {
          host.recover(pass.root.container)
          this.#lanes |= lane
          this.#drop(pass)
          if (lane === Urgent) this.enqueueUrgent(this)
          return
        }
      }
      if (pass.detachedTrees?.some((tree) => tree.isCurrent?.() === false)) {
        this.#lanes |= lane
        this.#drop(pass)
        return
      }
      if (pass.snapshots)
        for (const { owner } of pass.snapshots) {
          this.#changedStores?.delete(owner)
          this.#storeRetries.delete(owner)
        }
      // a settled pass commits values it did not recheck. a reader mounted before it has
      // no effect to notice a change made meanwhile, so it redraws in the next store pass
      if (settle && pass.snapshots)
        for (const { owner, getSnapshot, value } of pass.snapshots)
          if (!matchesExternalSnapshot(getSnapshot, value)) this.#refreshStore(owner)
      if (this.#staleLane === lane) this.#staleLane = 0
      if (this.#drops[lane] && !pass.unseen) {
        this.#drops[lane]--
        this.#endedAt[lane] = performance.now()
      }
      if (lane & (Store | Default))
        this.#transitionNext = (this.#lanes & Transition) !== 0 && !this.#unseenOnly
      let journaled = false
      let causes = 0
      const timing = pass.timing
      if (timing && recordPass) {
        const now = performance.now()
        timing.renderMs += now - sliceStart
        causes = this.#journalCauses[lane]
        journaled =
          journal?.(
            lane === Store ? Transition : lane === Default ? 3 : lane,
            causes,
            timing.renderMs,
            timing.yields,
            timing.component,
            now - this.#journalScheduledAt[lane],
          ) ?? false
        this.#journalCauses[lane] = 0
      }
      const devCommitStart = devJournal ? performance.now() : 0
      commitDepth++
      let completed = false
      try {
        this.#commit(pass, journaled ? journal : undefined)
        completed = true
      } finally {
        commitDepth--
        if (journaled) journal?.(completed)
      }
      if (devJournal && timing)
        devJournal(
          timing.component,
          causes,
          timing.renderMs,
          performance.now() - devCommitStart,
        )
      // react's nested update limit: commits that each schedule urgent work are an update loop.
      this.#nested = this.#lanes & Urgent ? this.#nested + 1 : 0
    } catch (error) {
      if (pass && this.#current !== pass.root) this.#discardDetachedTrees(pass)
      // a commit has consumed the lane already, and may have handed it to what waited
      if (this.#work) this.#lanes &= ~lane
      this.#work = null
      this.#release()
      if (this.#staleLane === lane) this.#staleLane = 0
      this.#nested = this.#lanes & Urgent ? this.#nested + 1 : 0
      if (isThenable(error)) this.#retry(this.#current.owner, error, lane)
      else if (this.options.onUncaughtError) this.options.onUncaughtError(error)
      else throw error
    }
  }

  #retry(owner: Owner, thenable: PromiseLike<unknown>, lane: Lane) {
    const existing = this.#waiting.get(thenable)
    if (existing) {
      existing.set(owner, (existing.get(owner) ?? 0) | lane)
      return
    }
    const waiting = new Map<Owner, number>([[owner, lane]])
    this.#waiting.set(thenable, waiting)
    const ping = () => {
      this.#waiting.delete(thenable)
      for (const [target, lanes] of waiting) {
        // a new boundary can resolve while the pass that captured it is still rendering.
        if (!target.mounted && !this.#work?.captures?.has(target)) continue
        for (const retryLane of [Urgent, Store, Default, Transition] as const)
          if (lanes & retryLane) this.#schedule(target, retryLane)
      }
    }
    thenable.then(ping, ping)
  }

  #capture(pass: Pass<I, C, H>, failed: Fiber<I, C, H>, error: unknown): boolean {
    const suspended = isThenable(error)
    for (let boundary = failed.parent; boundary; boundary = boundary.parent) {
      const checkpoint = this.#checkpoints?.get(boundary)
      if (checkpoint?.pass !== pass.id || pass.captures?.has(boundary.owner)) continue
      let capture: Capture
      if (suspended && boundary.tag === Suspense) {
        // store renders commit the fallback with the other readers.
        if (
          pass.lane === Transition &&
          boundary.alternate?.child?.props.mode === 'visible'
        )
          return false
        capture = { kind: 'suspend' }
      } else if (!suspended && boundary.classState?.boundary) {
        this.options.onCaughtError?.(error)
        capture = { kind: 'error', ...capturedError(failed, boundary, error) }
      } else continue
      const captures = (pass.captures ??= new Map())
      captures.set(boundary.owner, capture)
      if (suspended) this.#retry(boundary.owner, error, pass.lane)
      pass.completed.length = checkpoint.completed
      pass.deleted.length = checkpoint.deleted
      if (pass.placements) {
        for (let i = checkpoint.placements; i < pass.placements.length; i++)
          pass.placements[i]!.flags &= ~Placement
        pass.placements.length = checkpoint.placements
      }
      if (pass.retiredParents) pass.retiredParents.length = checkpoint.retiredParents
      if (pass.snapshots) pass.snapshots.length = checkpoint.snapshots
      pass.cursor = boundary
      pass.completing = false
      return true
    }
    return false
  }

  #checkpoint(pass: Pass<I, C, H>, fiber: Fiber<I, C, H>) {
    const checkpoints = (this.#checkpoints ??= new WeakMap())
    let checkpoint = checkpoints.get(fiber)
    if (!checkpoint) {
      checkpoint = {
        pass: 0,
        completed: 0,
        deleted: 0,
        placements: 0,
        retiredParents: 0,
        snapshots: 0,
      }
      checkpoints.set(fiber, checkpoint)
    }
    checkpoint.pass = pass.id
    checkpoint.completed = pass.completed.length
    checkpoint.deleted = pass.deleted.length
    checkpoint.placements = pass.placements?.length ?? 0
    checkpoint.retiredParents = pass.retiredParents?.length ?? 0
    checkpoint.snapshots = pass.snapshots?.length ?? 0
  }

  #recordRender(
    pass: Pass<I, C, H>,
    fiber: Fiber<I, C, H>,
    type: unknown,
    start: number,
  ) {
    const ms = performance.now() - start
    let source: Fiber<I, C, H> | null = fiber
    let cause: RenderCause | undefined
    for (; source; source = source.parent) {
      cause = this.#causes?.get(source.owner)?.[pass.lane]
      if (cause) break
    }
    const context = source !== fiber && pass.trace!.contextReaders?.has(fiber.owner)
    pass.trace!.renders.set(fiber, {
      name: componentName(fiber.type) ?? componentName(type) ?? 'Anonymous',
      lane: pass.lane,
      hook: context ? 'useContext' : (cause?.hook ?? null),
      trigger: context ? 'context' : (cause?.trigger ?? 'render'),
      interaction: cause?.interaction ?? false,
      ms,
    })
  }

  #begin(pass: Pass<I, C, H>, fiber: Fiber<I, C, H>): boolean {
    const previous = fiber.alternate
    const current = previous && previous.owner.mounted ? previous : null
    const props = fiber.props
    let children: unknown
    fiber.childScope = fiber.scope
    switch (fiber.tag) {
      case Root:
        children = pass.update.state
        break
      case Host: {
        if (typeof fiber.type !== 'string') throw new Error('Invalid host type')
        const hasText = this.host.shouldSetTextContent(fiber.type, props)
        if (hasText) {
          fiber.flags |= DirectText
          children = null
        } else {
          fiber.flags &= ~DirectText
          children = props.children
        }
        if (
          previous &&
          fiber.instance !== null &&
          !sameProps(previous.props, props, !(previous.flags & DirectText) && !hasText)
        )
          fiber.flags |= HostPropsChanged
        if (!previous && children == null) {
          fiber.output = children
          return false
        }
        break
      }
      case Text:
        return false
      case Fragment:
        children =
          Array.isArray(fiber.input) || iterable(fiber.input)
            ? fiber.input
            : props.children
        break
      case Portal:
        children = object(fiber.input) ? fiber.input.children : null
        break
      case Provider: {
        if (!object(fiber.type)) throw new Error('Invalid React context')
        const committed = current?.childScope
        const same = committed && Object.is(committed.value, props.value)
        if (committed && !same) this.#propagate(committed.subscribers, pass)
        fiber.childScope =
          committed && same && current?.scope === fiber.scope
            ? committed
            : {
                parent: fiber.scope,
                context: fiber.type,
                value: props.value,
                subscribers: committed?.subscribers ?? new Set(),
              }
        children = props.children
        break
      }
      case Consumer: {
        const context = object(fiber.type) ? fiber.type._context : null
        if (!object(context) || typeof props.children !== 'function')
          throw new Error('Invalid context consumer')
        const value = subscribeContext(fiber.scope, context, fiber.owner)
        const start = pass.trace ? performance.now() : undefined
        children = props.children(value)
        if (start !== undefined)
          this.#recordRender(pass, fiber, 'Context.Consumer', start)
        break
      }
      case Suspense: {
        const captured = pass.captures?.get(fiber.owner)
        if (
          !captured &&
          current &&
          current.input === fiber.input &&
          !((current.flags ^ fiber.flags) & Visibility) &&
          !((fiber.owner.lane | fiber.owner.childLanes) & pass.lane)
        )
          return false
        this.#checkpoint(pass, fiber)
        const show = captured?.kind === 'suspend'
        const primary = {
          $$typeof: ElementType,
          key: 'primary',
          type: SuspensePrimary,
          props: { mode: show ? 'hidden' : 'visible', children: props.children },
        }
        children = show
          ? [
              primary,
              {
                $$typeof: ElementType,
                key: 'fallback',
                type: FragmentType,
                props: { children: props.fallback },
              },
            ]
          : primary
        break
      }
      case Activity:
        if (
          fiber.type !== SuspensePrimary &&
          current &&
          current.input === fiber.input &&
          !((current.flags ^ fiber.flags) & Visibility) &&
          !((fiber.owner.lane | fiber.owner.childLanes) & pass.lane)
        )
          return false
        if (props.mode === 'hidden') {
          if (
            fiber.type === SuspensePrimary ||
            (pass.lane === Urgent && !(fiber.owner.childLanes & Urgent))
          ) {
            if (fiber.type !== SuspensePrimary)
              this.#schedule(fiber.owner, Transition, null, null, undefined, true)
            if (current) (pass.frozen ??= new Set()).add(fiber)
            return false
          }
        }
        children = props.children
        break
      case Component: {
        const refreshing =
          process.env.NODE_ENV === 'development' && this.#refreshing?.has(fiber.owner)
        if (fiber.classState?.boundary) {
          this.#checkpoint(pass, fiber)
          const error = pass.lane === Urgent ? this.#commitErrors?.get(fiber.owner) : null
          if (error) {
            const captures = (pass.captures ??= new Map())
            captures.set(fiber.owner, { kind: 'error', ...error })
          }
        }
        const sameInputs =
          current &&
          !refreshing &&
          !pass.captures?.has(fiber.owner) &&
          (fiber.scope === current.scope ||
            sameContextValues(
              fiber.scope,
              current.functionState?.contexts ?? emptyContexts,
            )) &&
          (current.input === fiber.input ||
            (current.props.ref === props.ref &&
              this.#compareMemo(fiber.type, current.props, props)))
        if (current && sameInputs && !(fiber.owner.lane & pass.lane)) {
          if (
            !(fiber.owner.childLanes & pass.lane) &&
            !((current.flags ^ fiber.flags) & Visibility)
          )
            return false
          children = current.output
          break
        }
        const component = this.#resolveComponent(fiber.type)
        if (!renderableComponent(component))
          throw new Error(invalidElementType(component, fiber))
        if (pass.timing && !pass.timing.component && fiber.owner.lane & pass.lane)
          pass.timing.component =
            componentName(fiber.type) ?? componentName(component) ?? ''
        if (process.env.NODE_ENV === 'development' && this.options.refreshFamily) {
          const types = (this.#refreshTypes ??= new WeakMap())
          types.set(fiber.owner, component)
        }
        if (isClassComponent(component)) {
          const context = 'contextType' in component ? component.contextType : null
          const captured = pass.captures?.get(fiber.owner)
          const start = pass.trace ? performance.now() : undefined
          const { record, children: output } = renderClass(
            component,
            props,
            object(context)
              ? subscribeContext(fiber.scope, context, fiber.owner)
              : emptyClassContext,
            fiber.classState,
            captured?.kind === 'error' ? captured : null,
            pass.lane,
            fiber.owner,
            this.#priority,
            this.#schedule,
          )
          if (start !== undefined) this.#recordRender(pass, fiber, component, start)
          fiber.classState = record
          if (record.instance.getSnapshotBeforeUpdate) this.#hasSnapshotClasses = true
          if (record.boundary) this.#checkpoint(pass, fiber)
          children = output
          break
        }
        const hooks = this.#spareHooks ?? []
        this.#spareHooks = null
        const paths = pass.hydration?.paths
        const treeId = paths ? (paths.get(fiber) ?? rootTreeId) : null
        const start = pass.trace ? performance.now() : undefined
        this.#hookScope = fiber.scope
        this.#hookPass = pass
        this.#hookTree = treeId
        this.#hookLocalId = 0
        const frame = this.#hookFrame
        const previousHooks = current?.functionState?.hooks
        frame.owner = fiber.owner
        frame.previous = previousHooks ?? emptyHooks
        frame.hooks = hooks
        frame.lane = pass.lane
        frame.hydrating = paths !== undefined
        frame.refreshing = refreshing
        frame.index = 0
        frame.rerender = false
        frame.retry = false
        frame.effects = false
        let contexts = emptyContexts
        let usedIds = 0
        try {
          children = renderWithHooks(renderComponent, component, props, frame)
          if (frame.contexts?.length) contexts = frame.contexts
        } finally {
          usedIds = this.#hookLocalId
          this.#hookScope = null
          this.#hookPass = null
          this.#hookTree = null
          frame.owner = leafOwner
          frame.previous = emptyHooks
          frame.hooks = emptyHooks
          frame.contexts = null
          frame.phaseUpdates = null
          if (!hooks.length) this.#spareHooks = hooks
        }
        if (start !== undefined) this.#recordRender(pass, fiber, component, start)
        if (
          current &&
          sameInputs &&
          previousHooks &&
          settledHooks(previousHooks, hooks)
        ) {
          // react's render bailout: an update that left every state equal keeps the
          // committed effects and children; the new hooks still consume their queues.
          for (let index = 0; index < hooks.length; index++)
            if (isEffect(hooks[index]!)) hooks[index] = previousHooks[index]!
          children = current.output
        }
        if (frame.effects) fiber.flags |= HasEffects
        else fiber.flags &= ~HasEffects
        fiber.functionState =
          hooks.length || contexts.length
            ? { hooks: hooks.length ? hooks : emptyHooks, contexts }
            : emptyFunctionState
        if (paths && treeId && usedIds) paths.set(fiber, childTreeId(treeId, 1, 0))
        break
      }
    }
    if (
      current &&
      Object.is(current.output, children) &&
      !((current.flags ^ fiber.flags) & Visibility) &&
      (fiber.tag !== Activity || current.props.mode === props.mode)
    ) {
      if (!(fiber.owner.childLanes & pass.lane)) return false
      this.#cloneChildren(fiber, current.child)
      return true
    }
    fiber.output = children
    this.#reconcile(pass, fiber, children)
    return true
  }

  #compareMemo(type: unknown, previous: Props, next: Props): boolean {
    if (reactType(type) !== MemoType || !object(type)) return false
    return typeof type.compare === 'function'
      ? !!type.compare(previous, next)
      : sameProps(previous, next)
  }

  #resolveComponent(type: unknown): unknown {
    for (;;) {
      if (process.env.NODE_ENV === 'development')
        type = this.options.refreshFamily?.(type)?.current ?? type
      if (!object(type)) break
      switch (reactType(type)) {
        case MemoType:
          type = type.type
          continue
        case LazyType:
          if (typeof type._init !== 'function') throw new Error('Invalid lazy component')
          type = type._init(type._payload)
          continue
      }
      break
    }
    return type
  }

  #sameType(fiber: Fiber<I, C, H>, child: Child): boolean {
    if (fiber.tag !== child.tag) return false
    if (fiber.type === child.type) return true
    if (process.env.NODE_ENV === 'development' && child.tag === Component) {
      const family = this.options.refreshFamily?.(fiber.type)
      return family !== undefined && family === this.options.refreshFamily?.(child.type)
    }
    return false
  }

  #cloneChildren(parent: Fiber<I, C, H>, first: Fiber<I, C, H> | null) {
    const hostParent =
      parent.tag === Host || parent.tag === Root || parent.tag === Portal
        ? parent
        : parent.hostParent
    let last: Fiber<I, C, H> | null = null
    parent.child = first
    for (let child = first; child; child = child.sibling) {
      const next = alternate(child)
      next.parent = parent
      next.hostParent = hostParent
      next.input = child.input
      next.props = child.props
      next.scope = parent.childScope
      next.index = child.index
      if (last) last.sibling = next
      else parent.child = next
      last = next
    }
    if (last) last.sibling = null
  }

  #reconcile(pass: Pass<I, C, H>, parent: Fiber<I, C, H>, children: unknown) {
    const isArray = Array.isArray(children)
    const isElement = !isArray && reactType(children) === ElementType
    if (!isElement && !isArray && isThenable(children)) children = readThenable(children)
    const previousParent = parent.alternate
    const deletedCount = pass.deleted.length
    let nextOld = previousParent?.child ?? null
    let last: Fiber<I, C, H> | null = null
    let keyed: Map<string | number, Fiber<I, C, H>> | null = null
    const hostParent =
      parent.tag === Host || parent.tag === Root || parent.tag === Portal
        ? parent
        : parent.hostParent!
    parent.child = null
    const values: readonly unknown[] | null = isElement
      ? null
      : Array.isArray(children)
        ? children
        : iterable(children)
          ? Array.from(children)
          : null
    const length = values?.length ?? 1
    const { description: child } = pass
    const { isBindableText, hoistContainer } = this.host
    const paths = pass.hydration?.paths
    const parentId = paths?.get(parent) ?? rootTreeId
    const hidden =
      parent.flags & Hidden || (parent.tag === Activity && parent.props.mode === 'hidden')
    const visibility =
      (hidden ? Hidden : 0) | (hidesHostChildren(parent) ? HostHidden : 0)
    let childHostContext = parent.hostContext
    let hostType =
      parent.tag === Host && typeof parent.type === 'string' ? parent.type : null
    let lastPlacedIndex = 0
    let moved = false
    const placementStart = pass.placements?.length ?? 0
    for (let position = 0; position < length; position++) {
      const input: unknown = values ? values[position] : children
      if (input == null || typeof input === 'boolean' || input === '') continue
      describe(input, child, isBindableText)
      if (hostType !== null) {
        childHostContext = this.host.getChildHostContext(
          childHostContext,
          hostType,
          parent.container,
        )
        hostType = null
      }
      if (hoistContainer && child.tag === Host && typeof child.type === 'string') {
        const target = hoistContainer(child.type, child.props, childHostContext)
        if (target !== null && hostParent.type !== target && hostParent.type !== 'head') {
          child.tag = Portal
          child.type = target
          child.input = { containerInfo: target, children: input }
        }
      }
      // only ancestors of stateful render nodes need descendant lanes.
      if (parent.owner === leafOwner && child.tag !== Host && child.tag !== Text)
        ensureHostOwner(parent)
      const key = child.key ?? position
      let previous: Fiber<I, C, H> | null
      if (!keyed && nextOld && (nextOld.key ?? nextOld.index) === key) {
        previous = nextOld
        nextOld = nextOld.sibling
        if (!this.#sameType(previous, child)) {
          pass.deleted.push(previous)
          previous = null
        }
      } else if (nextOld || keyed) {
        if (!keyed) {
          keyed = new Map()
          for (; nextOld; nextOld = nextOld.sibling) {
            const oldKey = nextOld.key ?? nextOld.index
            const existing = keyed.get(oldKey)
            if (existing) pass.deleted.push(existing)
            keyed.set(oldKey, nextOld)
          }
        }
        const match = keyed.get(key)
        previous = match && this.#sameType(match, child) ? match : null
        if (previous) keyed.delete(key)
      } else previous = null
      const container =
        child.tag === Portal ? this.#portalContainer(child.input) : parent.container
      const context =
        child.tag === Portal ? this.host.getRootHostContext(container) : childHostContext
      const fiber = previous
        ? alternate(previous)
        : new Fiber(
            child.tag,
            child.type,
            child.key,
            child.input,
            child.props,
            parent,
            container,
            context,
          )
      if (previous) {
        fiber.input = child.input
        fiber.props = child.props
        fiber.parent = parent
        fiber.sibling = null
        fiber.container = container
        fiber.hostContext = context
      }
      fiber.hostParent = hostParent
      fiber.scope = parent.childScope
      fiber.flags = (fiber.flags & ~Visibility) | visibility
      fiber.index = position
      if (paths) {
        const id =
          values && parent.tag !== Suspense
            ? childTreeId(parentId, length, position)
            : parentId
        paths.set(fiber, id)
      }
      if (previousParent) {
        if (!previous) {
          if (fiber.tag !== Portal) {
            fiber.flags |= Placement
            ;(pass.placements ??= []).push(fiber)
          }
        } else {
          const oldIndex = previous.index
          if (oldIndex < lastPlacedIndex) {
            moved = true
            if (fiber.tag !== Portal) {
              fiber.flags |= Placement
              ;(pass.placements ??= []).push(fiber)
            }
          } else {
            lastPlacedIndex = oldIndex
          }
        }
      }
      if (last) last.sibling = fiber
      else parent.child = fiber
      last = fiber
    }
    if (moved) minimizeMoves(pass.placements!, parent, placementStart)
    if (keyed) {
      for (const deleted of keyed.values()) pass.deleted.push(deleted)
    } else for (; nextOld; nextOld = nextOld.sibling) pass.deleted.push(nextOld)
    if (previousParent && pass.deleted.length > deletedCount)
      (pass.retiredParents ??= []).push(previousParent)
  }

  #portalContainer(input: unknown): C {
    if (!object(input) || !this.host.isContainer(input.containerInfo))
      throw new Error('Invalid React portal')
    this.#usesPortals = true
    return input.containerInfo
  }

  #adoptChildren(
    host: HydrationHost<I, C, H>,
    parent: Fiber<I, C, H>,
    instance: I | null,
  ): boolean {
    for (const fiber of this.#hostChildren(parent.child)) {
      if (instance === null) return false
      if (fiber.tag === Host && typeof fiber.type === 'string') {
        if (!host.matchesElement(instance, fiber.type, fiber.hostContext, fiber.props))
          return false
        if (
          !(fiber.flags & DirectText) &&
          !this.#adoptChildren(
            host,
            fiber,
            host.firstChild(instance, fiber.child !== null),
          )
        )
          return false
      } else if (
        !host.matchesText(
          instance,
          typeof fiber.input === 'string' && !parent.props.suppressHydrationWarning
            ? fiber.input
            : null,
        )
      ) {
        return false
      }
      fiber.instance = instance
      instance = host.nextSibling(instance)
    }
    return instance === null
  }

  *#prepareInitialHosts(pass: Pass<I, C, H>, listPreparation: boolean): HostPreparation {
    const { host } = this
    const prepare = host.prepareInitialInstance!
    const childLists = new Map<Fiber<I, C, H>, I[] | null>()
    for (const fiber of pass.completed) {
      yield
      if (fiber.alternate) continue
      let complete = true
      if (fiber.tag === Host && typeof fiber.type === 'string') {
        fiber.instance = prepare(
          fiber.type,
          fiber.props,
          fiber.container,
          fiber.hostContext,
        )
        const children = childLists.get(fiber)
        complete = children !== null
        if (fiber.instance !== null && children) {
          for (const child of children) {
            host.appendInitialChild(fiber.instance, child)
            yield
          }
          fiber.flags |= InitialChildrenPrepared
        }
        childLists.delete(fiber)
        const parent = fiber.hostParent
        if (
          complete &&
          fiber.instance !== null &&
          children &&
          (parent?.tag !== Host || parent.alternate)
        ) {
          const tree = host.prepareDetachedTree?.(
            fiber.instance,
            parent?.tag === Host ? (parent.alternate?.instance ?? null) : null,
            listPreparation
              ? 'speculative-list-row'
              : fiber.flags & HostHidden
                ? 'hidden'
                : 'transition',
          )
          if (tree) {
            ;(pass.detachedTrees ??= []).push(tree)
            yield* tree.prepare()
          }
        }
      } else if (fiber.tag === Text && typeof fiber.input === 'string') {
        fiber.instance = host.createTextInstance(
          fiber.input,
          fiber.container,
          fiber.hostContext,
        )
      }
      const parent = fiber.hostParent
      if (
        parent?.tag !== Host ||
        parent.alternate ||
        (fiber.tag !== Host && fiber.tag !== Text)
      )
        continue
      const siblings = childLists.get(parent)
      if (siblings === null) continue
      if (!complete || fiber.instance === null) childLists.set(parent, null)
      else if (siblings) siblings.push(fiber.instance)
      else childLists.set(parent, [fiber.instance])
    }
  }

  #discardDetachedTrees(pass: Pass<I, C, H>) {
    if (pass.detachedTrees) for (const tree of pass.detachedTrees) tree.discard()
    pass.detachedTrees = undefined
  }

  #commit(pass: Pass<I, C, H>, mutationEnd?: () => void) {
    const { host } = this
    let containers: Iterable<C> = [pass.root.container]
    if (this.#usesPortals) {
      const involved = new Set(containers)
      const addPortal = (node: Fiber<I, C, H>) => {
        if (node.tag === Portal) involved.add(node.container)
      }
      for (const fiber of pass.completed) addPortal(fiber)
      if (pass.frozen)
        for (const frozen of pass.frozen)
          if (frozen.alternate?.props.mode !== 'hidden')
            for (let child = frozen.child; child; child = child.sibling)
              this.#visitSubtree(child, addPortal)
      for (const fiber of pass.deleted) this.#visitSubtree(fiber, addPortal)
      containers = involved
    }
    // consume this pass before commit callbacks can schedule new work.
    for (let index = 0; index < pass.completed.length; index++) {
      const fiber = pass.completed[index]!
      if (fiber.owner === leafOwner) continue
      fiber.owner.lane &= ~pass.lane
      // a fallback leaves the primary's child updates pending until reveal.
      if (!pass.frozen?.has(fiber) || fiber.type !== SuspensePrimary)
        fiber.owner.childLanes &= ~pass.lane
      const causes = this.#causes?.get(fiber.owner)
      if (causes) delete causes[pass.lane]
    }
    this.#release()
    for (const container of containers) host.prepareForCommit(container)

    let classSnapshots: Map<Fiber<I, C, H>, unknown> | undefined
    if (this.#hasSnapshotClasses) {
      for (const fiber of pass.completed) {
        if (fiber.flags & (Hidden | Unchanged) || !fiber.classState) continue
        const previous = fiber.alternate?.classState
        const next = fiber.classState
        if (
          !next.connected ||
          !previous ||
          previous === next ||
          !next.instance.getSnapshotBeforeUpdate
        )
          continue
        const { instance } = next
        const oldProps = instance.props
        const oldState = instance.state
        const oldContext = instance.context
        instance.props = next.props
        instance.state = next.state
        instance.context = next.context
        try {
          ;(classSnapshots ??= new Map()).set(
            fiber,
            this.#invokeCommit(fiber, () =>
              instance.getSnapshotBeforeUpdate?.(previous.props, previous.state),
            ),
          )
        } finally {
          instance.props = oldProps
          instance.state = oldState
          instance.context = oldContext
        }
      }
    }
    // a host element that lost every child takes them out in one host call
    let emptied: Map<I, I[]> | null = null
    if (pass.retiredParents)
      for (const { alternate: parent } of pass.retiredParents)
        if (parent?.tag === Host && parent.child === null && parent.instance !== null)
          (emptied ??= new Map()).set(parent.instance, [])
    for (let index = 0; index < pass.deleted.length; index++) {
      const deleted = pass.deleted[index]!
      const parent = deleted.hostParent
      const canRemove =
        parent !== null && (parent.tag !== Host || parent.instance !== null)
      this.#commitDeletion(
        deleted,
        parent,
        canRemove,
        parent?.instance != null ? emptied?.get(parent.instance) : undefined,
      )
    }
    if (emptied)
      for (const [parent, children] of emptied)
        if (children.length) this.host.removeChildren(parent, children)

    const layout: Fiber<I, C, H>[] = []
    // commit runs once per pass, mostly before v8 optimizes it, where indexed loops allocate no iterators.
    const { completed } = pass
    for (let index = 0; index < completed.length; index++) {
      const fiber = completed[index]!
      if (fiber.flags & Unchanged) continue
      const previous = fiber.alternate
      const { props, type } = fiber
      // the server sends no portal, so hydration creates what is inside one
      const adopted =
        pass.hydration !== null && fiber.tag !== Portal && fiber.instance !== null
      if (fiber.tag === Host && typeof type === 'string') {
        const instance = fiber.instance
        if (instance !== null && previous) {
          const hadText = (previous.flags & DirectText) !== 0
          const hasText = (fiber.flags & DirectText) !== 0
          if (hadText && !hasText) host.resetTextContent(instance)
          if (fiber.flags & HostPropsChanged)
            host.commitUpdate(instance, type, previous.props, props)
        } else if (instance !== null && pass.hydration) {
          pass.hydration.host.hydrateElement(instance, props)
        } else if (instance === null) {
          fiber.instance = host.createInstance(
            type,
            props,
            fiber.container,
            fiber.hostContext,
          )
        }
      } else if (fiber.tag === Text && typeof fiber.input === 'string') {
        if (fiber.instance === null)
          fiber.instance = host.createTextInstance(
            fiber.input,
            fiber.container,
            fiber.hostContext,
          )
        else if (typeof previous?.input === 'string' && previous.input !== fiber.input)
          host.commitTextUpdate(fiber.instance, previous.input, fiber.input)
      } else if (fiber.tag === Text && fiber.type === BoundText) {
        fiber.instance ??= host.createTextInstance('', fiber.container, fiber.hostContext)
        if (!previous || previous.input !== fiber.input)
          host.commitBindableText?.(fiber.instance, fiber.input)
      }
      const hidden = fiber.flags & Hidden
      const previousFlags = previous?.flags ?? 0
      if ((previousFlags ^ fiber.flags) & Visibility)
        this.#changeVisibility(fiber, previousFlags)
      if (pass.frozen?.has(fiber) && previous?.props.mode !== 'hidden')
        this.#freeze(fiber)
      if (
        !adopted &&
        !previous &&
        fiber.child &&
        !(fiber.flags & InitialChildrenPrepared)
      ) {
        if (fiber.tag === Host && fiber.instance !== null) {
          const child = fiber.child
          if (!child.sibling && (child.tag === Host || child.tag === Text))
            host.appendInitialChild(fiber.instance, child.instance!)
          else this.#appendInitialHostChildren(fiber.instance, child)
        } else if (fiber.tag === Portal || (fiber.tag === Root && !pass.hydration)) {
          this.#appendInitialContainerChildren(fiber.container, fiber.child)
        }
      }
      if (
        (fiber.tag === Host || fiber.classState) &&
        previous &&
        previous.props.ref !== props.ref
      ) {
        if (fiber.detach) this.#invokeCommit(fiber, fiber.detach)
        fiber.detach = null
      }
      // the host mount hook only applies autofocus.
      let needsLayout =
        !hidden &&
        (fiber.classState !== null ||
          (fiber.tag === Host && (props.ref != null || (!previous && !!props.autoFocus))))
      if (fiber.flags & HasEffects) {
        const { hooks } = fiber.functionState!
        for (let index = 0; index < hooks.length; index++) {
          const hook = hooks[index]!
          if (hook.kind === 'insertion' && hook.changed) this.#runEffect(fiber, hook)
          if (
            !hidden &&
            (hook.kind === 'layout' || hook.kind === 'passive') &&
            hook.changed
          ) {
            if (hook.kind === 'layout') this.#cleanupEffect(fiber, hook)
            needsLayout = true
          }
        }
      }
      if (needsLayout) layout.push(fiber)
    }
    if (pass.placements && !pass.hydration) {
      const { placements } = pass
      for (let index = placements.length - 1; index >= 0; index--) {
        const fiber = placements[index]!
        if (!(fiber.flags & Placement)) continue
        const hostParent = fiber.hostParent!
        let covered = false
        for (
          let ancestor = fiber.parent;
          ancestor && ancestor !== hostParent;
          ancestor = ancestor.parent
        ) {
          if (ancestor.flags & Placement) {
            covered = true
            break
          }
        }
        fiber.flags &= ~Placement
        if (covered) continue
        const anchor = this.#hostSibling(fiber, hostParent)
        this.#insertPlacement(fiber, hostParent, anchor)
      }
    }
    for (const container of containers) host.resetAfterCommit(container)
    // swap current only after host mutations flush so an aborted commit never leaves unattached refs marked mounted.
    this.#current = pass.root
    this.#update = pass.update
    commitQueue(pass.update)
    for (let index = 0; index < completed.length; index++) {
      const fiber = completed[index]!
      if (
        this.#usesPortals &&
        host.mountPortalChild &&
        !fiber.alternate &&
        fiber.tag === Host &&
        fiber.hostParent?.tag === Portal &&
        reactType(fiber.hostParent.input) === PortalType &&
        fiber.instance !== null
      ) {
        const ancestors: I[] = []
        for (let parent = fiber.hostParent.hostParent; parent; parent = parent.hostParent)
          if (parent.instance !== null) ancestors.push(parent.instance)
        host.mountPortalChild(fiber.instance, ancestors, pass.root.container)
      }
      if (fiber.owner === leafOwner) continue
      fiber.owner.mounted = true
      const hidden = (fiber.flags & Hidden) !== 0
      // what a hidden tree was left with is seen once the tree is, but for rows ahead of a scroll
      if (fiber.owner.hidden && !hidden && fiber.owner.lane & Transition)
        this.#unseenOnly = this.#listPreparationOnly
      fiber.owner.hidden = hidden
      if (fiber.flags & Unchanged) continue
      if (process.env.NODE_ENV === 'development') this.#refreshing?.delete(fiber.owner)
      if (fiber.classState) {
        commitClass(fiber.classState)
        this.classes.set(fiber.classState.instance, fiber)
        if (pass.lane === Urgent) this.#commitErrors?.delete(fiber.owner)
      }
      if (fiber.owner.pendingStateUpdates) {
        let remaining = fiber.owner.pendingStateUpdates
        for (const hook of fiber.functionState?.hooks ?? emptyHooks) {
          if (hook.kind !== 'state' || !hook.value.consumed) continue
          remaining -= hook.value.consumed
          commitQueue(hook.value)
          if (!remaining) break
        }
        fiber.owner.pendingStateUpdates = remaining
      }
    }
    mutationEnd?.()
    if (pass.trace && this.options.diagnostics?.active())
      this.#reportCommit(pass, this.options.diagnostics)
    for (let index = 0; index < layout.length; index++) {
      const fiber = layout[index]!
      if (fiber.flags & Hidden) continue
      const ref = fiber.props.ref
      if (fiber.tag === Host && fiber.instance !== null) {
        if (!fiber.alternate && fiber.props.autoFocus && typeof fiber.type === 'string')
          host.commitMount(fiber.instance, fiber.type, fiber.props)
        if (ref != null && !fiber.detach)
          this.#attachCommitRef(fiber, ref, host.getPublicInstance(fiber.instance))
      }
      const component = fiber.classState
      if (component) {
        const previous = fiber.alternate?.classState
        const { instance, caught } = component
        if (!component.connected) {
          component.connected = true
          if (instance.componentDidMount)
            this.#invokeCommit(fiber, () => instance.componentDidMount?.())
        } else if (previous && previous !== component && instance.componentDidUpdate)
          this.#invokeCommit(fiber, () =>
            instance.componentDidUpdate?.(
              previous.props,
              previous.state,
              classSnapshots?.get(fiber),
            ),
          )
        if (ref != null && !fiber.detach) this.#attachCommitRef(fiber, ref, instance)
        if (caught && previous !== component && instance.componentDidCatch)
          this.#invokeCommit(fiber, () =>
            instance.componentDidCatch?.(caught.error, {
              componentStack: caught.componentStack,
            }),
          )
        for (const callback of component.callbacks.splice(0))
          this.#invokeCommit(fiber, callback)
      }
      if (!(fiber.flags & HasEffects)) continue
      const hooks = fiber.functionState!.hooks
      for (let slot = 0; slot < hooks.length; slot++) {
        const hook = hooks[slot]!
        if (hook.kind === 'layout' && hook.changed) this.#runEffect(fiber, hook)
        if (hook.kind === 'passive' && hook.changed)
          this.#passive.push({ fiber, work: hook })
      }
    }
    if (pass.retiredParents) {
      // keep old sibling links through placement, then release deleted branches from alternates.
      for (const parent of pass.retiredParents) {
        let child = parent.child
        parent.child = null
        parent.output = null
        while (child) {
          const sibling = child.sibling
          child.sibling = null
          child = sibling
        }
      }
    }
    // like react, passive effects run in a scheduler task so an effect that updates state yields.
    if (this.#passive.length && !this.#passiveTask)
      this.#passiveTask = this.options.scheduler.schedule(this.#runPassive)
  }

  #reportCommit(pass: Pass<I, C, H>, diagnostics: RenderDiagnostics<I, C>) {
    const renders: ComponentRender[] = []
    const highlights = new Map<number, RenderHighlight>()
    const nodeId = diagnostics.highlightsEnabled?.()
      ? diagnostics.highlightNodeId
      : undefined
    const severity = { sync: 2, slow: 1, transition: 0 }
    const rendered = pass.trace!.renders
    const bailedOut = (fiber: Fiber<I, C, H>) =>
      fiber.tag === Component && !rendered.has(fiber)
    // a host box holding a component that bailed out shows content this commit did not render
    const holdsBailout = (first: Fiber<I, C, H> | null): boolean => {
      for (let child = first; child; child = child.sibling) {
        if (child.flags & Hidden) continue
        if (child.tag === Component) {
          if (bailedOut(child)) return true
          continue
        }
        if (holdsBailout(child.child)) return true
      }
      return false
    }
    const reparented = this.#detectReparents(pass, rendered)
    for (const fiber of pass.completed) {
      if (fiber.tag !== Component) continue
      const render = rendered.get(fiber)
      if (!render) continue
      const reparent = reparented?.get(fiber)
      renders.push(reparent ? { ...render, reparent } : render)
      if (!nodeId || fiber.flags & Hidden) continue
      const kind = renderKind(render)
      const collect = (first: Fiber<I, C, H> | null) => {
        for (let child = first; child; child = child.sibling) {
          if (child.flags & Hidden || bailedOut(child)) continue
          if (child.instance === null) {
            collect(child.child)
            continue
          }
          const id = nodeId(child.instance)
          if (id === undefined) continue
          const existing = highlights.get(id)
          if (
            !existing ||
            severity[kind] > severity[existing.kind] ||
            (kind === existing.kind && render.ms > existing.ms)
          )
            highlights.set(id, {
              nodeId: id,
              kind,
              ms: render.ms,
              label: render.name,
              container: existing?.container ?? holdsBailout(child.child),
            })
        }
      }
      collect(fiber.child)
    }
    diagnostics.commit(pass.root.container, renders, [...highlights.values()])
  }

  #fiberParentLabel(fiber: Fiber<I, C, H>): string {
    for (let current = fiber.parent; current; current = current.parent) {
      if (current.tag === Component) return componentName(current.type) ?? 'Anonymous'
      if (current.tag === Host && typeof current.type === 'string') return current.type
    }
    return 'Root'
  }

  #countComponentSubtree(fiber: Fiber<I, C, H>): number {
    let count = 0
    this.#visitComponentSubtree(fiber, () => {
      count++
    })
    return count
  }

  #detectReparents(pass: Pass<I, C, H>, rendered: Map<Fiber<I, C, H>, ComponentRender>) {
    if (!pass.deleted.length) return null
    const deletedByType = new Map<unknown, Fiber<I, C, H>[]>()
    for (const root of pass.deleted) {
      this.#visitComponentSubtree(root, (fiber) => {
        const bucket = deletedByType.get(fiber.type)
        if (bucket) bucket.push(fiber)
        else deletedByType.set(fiber.type, [fiber])
      })
    }
    if (!deletedByType.size) return null
    const mountedMatches = new Set<Fiber<I, C, H>>()
    for (const fiber of pass.completed) {
      if (
        fiber.tag === Component &&
        !fiber.alternate &&
        rendered.has(fiber) &&
        deletedByType.has(fiber.type)
      ) {
        mountedMatches.add(fiber)
      }
    }
    if (!mountedMatches.size) return null
    const results = new Map<Fiber<I, C, H>, NonNullable<ComponentRender['reparent']>>()
    for (const fiber of mountedMatches) {
      let ancestorReparented = false
      for (let parent = fiber.parent; parent; parent = parent.parent) {
        if (mountedMatches.has(parent)) {
          ancestorReparented = true
          break
        }
      }
      if (ancestorReparented) continue
      const candidates = deletedByType.get(fiber.type)
      if (!candidates?.length) continue
      const nextParent = this.#fiberParentLabel(fiber)
      const matchIndex = candidates.findIndex(
        (candidate) =>
          candidate.key !== fiber.key || this.#fiberParentLabel(candidate) !== nextParent,
      )
      const [previous] = candidates.splice(matchIndex >= 0 ? matchIndex : 0, 1)
      results.set(fiber, {
        subtree: this.#countComponentSubtree(fiber),
        previousParent: this.#fiberParentLabel(previous),
        nextParent,
        keyChanged: previous.key !== fiber.key,
      })
    }
    return results.size ? results : null
  }

  #visitComponentSubtree(fiber: Fiber<I, C, H>, visit: (node: Fiber<I, C, H>) => void) {
    if (fiber.owner === leafOwner) return
    if (fiber.tag === Component) visit(fiber)
    for (let child = fiber.child; child; child = child.sibling)
      this.#visitComponentSubtree(child, visit)
  }

  #visitSubtree(fiber: Fiber<I, C, H>, visit: (node: Fiber<I, C, H>) => void) {
    visit(fiber)
    for (let child = fiber.child; child; child = child.sibling)
      this.#visitSubtree(child, visit)
  }

  #freeze(parent: Fiber<I, C, H>) {
    const visibility = Hidden | (hidesHostChildren(parent) ? HostHidden : 0)
    for (let fiber = parent.child; fiber; fiber = fiber.sibling) {
      const previousFlags = fiber.flags
      if ((previousFlags & Visibility) === visibility) continue
      fiber.flags = (previousFlags & ~Visibility) | visibility
      if (fiber.owner !== leafOwner) fiber.owner.hidden = true
      this.#changeVisibility(fiber, previousFlags)
      this.#freeze(fiber)
    }
  }

  #changeVisibility(fiber: Fiber<I, C, H>, previousFlags: number) {
    const instance = fiber.instance
    if (instance !== null && (previousFlags ^ fiber.flags) & HostHidden) {
      const hidden = !!(fiber.flags & HostHidden)
      if (fiber.tag === Host) {
        if (hidden) this.host.hideInstance(instance)
        else this.host.unhideInstance(instance, fiber.props)
      } else if (fiber.tag === Text) {
        if (hidden) this.host.hideTextInstance(instance)
        else
          this.host.unhideTextInstance(
            instance,
            typeof fiber.input === 'string' ? fiber.input : '',
          )
      }
    }
    if (!(fiber.flags & Hidden) || previousFlags & Hidden) return
    this.#changedStores?.delete(fiber.owner)
    if (fiber.classState) this.#disconnectClass(fiber, fiber.classState)
    if (fiber.detach) this.#invokeCommit(fiber, fiber.detach)
    fiber.detach = null
    if (!(fiber.flags & HasEffects)) return
    for (const hook of fiber.functionState!.hooks) {
      if (hook.kind !== 'layout' && hook.kind !== 'passive') continue
      this.#cleanupEffect(fiber, hook)
      hook.changed = true
    }
  }

  #invokeCommit<A extends unknown[], T>(
    fiber: Fiber<I, C, H>,
    callback: (...args: A) => T,
    ...args: A
  ): T | undefined {
    try {
      return callback(...args)
    } catch (error) {
      for (let boundary = fiber.parent; boundary; boundary = boundary.parent) {
        if (!boundary.owner.mounted || !boundary.classState?.boundary) continue
        this.options.onCaughtError?.(error)
        const errors = (this.#commitErrors ??= new Map())
        if (!errors.has(boundary.owner))
          errors.set(boundary.owner, capturedError(fiber, boundary, error))
        this.#schedule(boundary.owner, Urgent)
        return
      }
      if (this.options.onUncaughtError) this.options.onUncaughtError(error)
      else throw error
    }
  }

  #disconnectClass(fiber: Fiber<I, C, H>, component: ClassState) {
    if (!component.connected) return
    component.connected = false
    const { instance } = component
    if (instance.componentWillUnmount)
      this.#invokeCommit(fiber, () => instance.componentWillUnmount?.())
  }

  #attachCommitRef(fiber: Fiber<I, C, H>, ref: unknown, value: unknown) {
    fiber.detach =
      this.#invokeCommit(fiber, attachRef, ref, value) ??
      (typeof ref === 'function'
        ? () => {
            ref(null)
          }
        : null)
  }

  #cleanupEffect(fiber: Fiber<I, C, H>, hook: Effect) {
    const cleanup = hook.cleanup
    if (!cleanup) return
    hook.cleanup = null
    if (hook.kind === 'passive') this.#passive.push({ fiber, work: cleanup })
    else if (hook.kind === 'layout') this.#invokeLayoutEffect(fiber, cleanup)
    else this.#invokeCommit(fiber, cleanup)
  }

  #runEffect(fiber: Fiber<I, C, H>, hook: Effect) {
    if (hook.cleanup) {
      if (hook.kind === 'layout') this.#invokeLayoutEffect(fiber, hook.cleanup)
      else this.#invokeCommit(fiber, hook.cleanup)
    }
    hook.changed = false
    hook.cleanup =
      (hook.kind === 'layout'
        ? this.#invokeLayoutEffect(fiber, hook.create)
        : this.#invokeCommit(fiber, hook.create)) ?? null
  }

  #invokeLayoutEffect<T>(fiber: Fiber<I, C, H>, work: () => T) {
    this.#inLayoutEffect = true
    try {
      return this.#invokeCommit(fiber, work)
    } finally {
      this.#inLayoutEffect = false
    }
  }

  #hostChildren(first: Fiber<I, C, H> | null): Fiber<I, C, H>[] {
    const result: Fiber<I, C, H>[] = []
    const collect = (node: Fiber<I, C, H> | null) => {
      for (let child = node; child; child = child.sibling) {
        if (child.tag === Host || child.tag === Text) result.push(child)
        else if (child.tag !== Portal) collect(child.child)
      }
    }
    collect(first)
    return result
  }

  #appendInitialHostChildren(parent: I, first: Fiber<I, C, H> | null) {
    for (let child = first; child; child = child.sibling) {
      if (child.tag === Host || child.tag === Text)
        this.host.appendInitialChild(parent, child.instance!)
      else if (child.tag !== Portal) this.#appendInitialHostChildren(parent, child.child)
    }
  }

  #appendInitialContainerChildren(container: C, first: Fiber<I, C, H> | null) {
    for (let child = first; child; child = child.sibling) {
      if (child.tag === Host || child.tag === Text)
        this.host.appendChildToContainer(container, child.instance!)
      else if (child.tag !== Portal)
        this.#appendInitialContainerChildren(container, child.child)
    }
  }

  #commitDeletion(
    fiber: Fiber<I, C, H>,
    hostParent: Fiber<I, C, H> | null,
    removeHost: boolean,
    removed?: I[],
  ) {
    if (fiber.owner !== leafOwner) {
      fiber.owner.mounted = false
      this.#changedStores?.delete(fiber.owner)
      if (fiber.owner.subscriptions) {
        for (const subscribers of fiber.owner.subscriptions)
          subscribers.delete(fiber.owner)
        fiber.owner.subscriptions = null
      }
    }
    if (fiber.classState) {
      this.#commitErrors?.delete(fiber.owner)
      this.#disconnectClass(fiber, fiber.classState)
      this.classes.delete(fiber.classState.instance)
    }
    if (fiber.detach) this.#invokeCommit(fiber, fiber.detach)
    const isHost = fiber.tag === Host || fiber.tag === Text
    const childParent = isHost || fiber.tag === Portal ? fiber : hostParent
    const childRemove = fiber.tag === Portal || (removeHost && !isHost)
    if (fiber.flags & HasEffects) {
      const hooks = fiber.functionState!.hooks
      for (let index = 0; index < hooks.length; index++) {
        const hook = hooks[index]!
        if (
          hook.kind === 'passive' ||
          hook.kind === 'insertion' ||
          hook.kind === 'layout'
        )
          this.#cleanupEffect(fiber, hook)
      }
    }
    const childRemoved = childRemove && fiber.tag !== Portal ? removed : undefined
    for (let child = fiber.child; child; child = child.sibling)
      this.#commitDeletion(child, childParent, childRemove, childRemoved)
    // cleanups inside an element still find it in place
    const { host } = this
    const { instance } = fiber
    if (instance === null) return
    if (isHost && removeHost && hostParent !== null) {
      if (removed) removed.push(instance)
      else if (hostParent.instance !== null)
        host.removeChild(hostParent.instance, instance)
      else host.removeChildFromContainer(hostParent.container, instance)
    }
    host.disposeInstance?.(instance)
  }

  #hostSibling(fiber: Fiber<I, C, H>, hostParent: Fiber<I, C, H>): I | null {
    for (
      let node: Fiber<I, C, H> | null = fiber;
      node && node !== hostParent;
      node = node.parent
    ) {
      for (let sibling = node.sibling; sibling; sibling = sibling.sibling) {
        if (sibling.flags & Placement) continue
        const found = firstStableHost(sibling)
        if (found !== null) return found
      }
    }
    return null
  }

  #insertPlacement(node: Fiber<I, C, H>, hostParent: Fiber<I, C, H>, anchor: I | null) {
    if (node.tag === Host || node.tag === Text) {
      const child = node.instance
      if (child === null) return
      const { host } = this
      if (hostParent.instance !== null) {
        if (anchor === null) host.appendChild(hostParent.instance, child)
        else host.insertBefore(hostParent.instance, child, anchor)
      } else if (anchor === null) {
        host.appendChildToContainer(hostParent.container, child)
      } else {
        host.insertInContainerBefore(hostParent.container, child, anchor)
      }
      return
    }
    if (node.tag === Portal) return
    for (let child = node.child; child; child = child.sibling)
      this.#insertPlacement(child, hostParent, anchor)
  }
}

// lastPlacedIndex moves every row after one that moved forward; keep the longest run of
// rows still in their old order and move only the others
function minimizeMoves<I, C, H>(
  placements: Fiber<I, C, H>[],
  parent: Fiber<I, C, H>,
  start: number,
) {
  const previous: number[] = []
  for (let fiber = parent.child; fiber; fiber = fiber.sibling)
    if (fiber.alternate && fiber.tag !== Portal) previous.push(fiber.alternate.index)
  const kept = longestIncreasing(previous)
  placements.length = start
  let index = 0
  for (let fiber = parent.child; fiber; fiber = fiber.sibling) {
    if (fiber.tag === Portal) continue
    if (fiber.alternate && kept[index++]) fiber.flags &= ~Placement
    else {
      fiber.flags |= Placement
      placements.push(fiber)
    }
  }
}

function firstStableHost<I, C, H>(node: Fiber<I, C, H>): I | null {
  if (node.flags & Placement) return null
  if (node.tag === Host || node.tag === Text) return node.instance
  if (node.tag === Portal) return null
  for (let child = node.child; child; child = child.sibling) {
    const found = firstStableHost(child)
    if (found !== null) return found
  }
  return null
}

function firstHost<I, C, H>(first: Fiber<I, C, H> | null): I | null {
  for (let fiber = first; fiber; fiber = fiber.sibling) {
    if (fiber.instance !== null) return fiber.instance
    if (fiber.tag === Portal) continue
    const child = firstHost(fiber.child)
    if (child !== null) return child
  }
  return null
}

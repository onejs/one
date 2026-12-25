import { startTransition } from 'react'
import { ActionState, isOptimistic, onTransitionDone } from './actionState'
import {
  createQueue,
  Transition,
  Urgent,
  updateQueue,
  type Lane,
  type QueueState,
  type Update,
} from './lanes'
import {
  ContextType,
  getInternals,
  isThenable,
  reactType,
  readGetter,
  readThenable,
} from './reactBridge'
import type { HostProps } from './hostContract'
import type { RenderHook } from './renderDiagnostics'

type Dependencies = readonly unknown[] | null | undefined
type EffectCreate = () => void | (() => void)
type State = {
  kind: 'state'
  value: QueueState<unknown, unknown>
  dispatch: (action: unknown, lane?: Lane) => void
}
export type Effect = {
  kind: 'insertion' | 'layout' | 'passive'
  deps: Dependencies
  create: EffectCreate
  cleanup: (() => void) | null
  changed: boolean
}
type Memo = { kind: 'memo'; deps: Dependencies; value: unknown }
type Stable = { kind: 'stable'; value: unknown }
type Deferred = { kind: 'deferred'; value: unknown }
type Cache = { kind: 'cache'; value: unknown[]; spare: unknown[] | null }
type StoreHook = { kind: 'store'; store: Store; value: unknown }
export type Hook = State | Effect | Memo | Stable | Deferred | Cache | StoreHook

export type Owner = {
  parent: Owner | null
  lane: number
  childLanes: number
  mounted: boolean
  hidden: boolean
  subscriptions: Set<Owner>[] | null
  pendingStateUpdates: number
}

type ContextRead = { context: object; value: unknown }

export type RenderHooks = {
  owner: Owner
  lane: Lane
  hydrating: boolean
  refreshing?: boolean
  previous: Hook[]
  hooks: Hook[]
  read(context: object): unknown
  contexts: ContextRead[] | null
  schedule(owner: Owner, lane: Lane, hook?: RenderHook, update?: Update<unknown>): void
  refreshStore?: (owner: Owner) => void
  priority(): Lane
  id(): string
  verify(getSnapshot: () => unknown, value: unknown, committed: unknown): void
  index: number
  // whether this render used an effect hook
  effects: boolean
  rerender: boolean
  phaseUpdates: Map<QueueState<unknown, unknown>['queue'], unknown[]> | null
  retry: boolean
}

let current: RenderHooks | null = null
const memoCacheSentinel = /* @__PURE__ */ Symbol.for('react.memo_cache_sentinel')

export function renderWithHooks<T>(
  render: (component: T, props: HostProps) => unknown,
  component: T,
  props: HostProps,
  frame: RenderHooks,
): unknown {
  const internals = getInternals()
  const previousFrame = current
  const previousDispatcher = internals.H
  current = frame
  internals.H = dispatcher
  try {
    let result = render(component, props)
    for (let retry = 0; frame.rerender; retry++) {
      if (retry === 24) throw new Error('Too many re-renders')
      frame.previous = frame.hooks.slice()
      frame.index = 0
      if (frame.contexts) frame.contexts.length = 0
      frame.refreshing = false
      frame.rerender = false
      frame.retry = true
      result = render(component, props)
    }
    if (frame.previous.length && frame.index !== frame.previous.length)
      throw new Error('Rendered fewer hooks than expected')
    return result
  } finally {
    internals.H = previousDispatcher
    current = previousFrame
  }
}

function active(): RenderHooks {
  if (!current) throw new Error('Hooks can only be called during render')
  return current
}

function sameDeps(previous: Dependencies, next: Dependencies) {
  if (previous == null || next == null) return false
  const length = previous.length
  if (length !== next.length) return false
  for (let index = 0; index < length; index++) {
    const a = previous[index]
    const b = next[index]
    if (
      a === b ? a === 0 && typeof b === 'number' && 1 / a !== 1 / b : a === a || b === b
    ) {
      if (a !== undefined || index in previous) return false
    }
  }
  return true
}

function useQueue(
  initial: unknown,
  reducer: (state: unknown, action: unknown) => unknown,
  kind: RenderHook,
  init?: (value: unknown) => unknown,
  acceptsLane = false,
): State {
  const frame = active()
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== 'state') throw new Error('Hook order changed')
  let value = previous
    ? frame.retry
      ? previous.value
      : updateQueue(previous.value, frame.lane, reducer)
    : createQueue<unknown, unknown>(init ? init(initial) : initial)
  const phase = frame.phaseUpdates?.get(value.queue)
  if (phase) {
    let state = value.state
    for (const update of phase) state = reducer(state, update)
    value = { ...value, state, baseState: value.base.length ? value.baseState : state }
    frame.phaseUpdates?.delete(value.queue)
  }
  const { owner, schedule, priority } = frame
  const queue = value.queue
  queue.rendered = value.state
  const dispatch =
    previous?.dispatch ??
    ((action: unknown, forcedLane?: Lane) => {
      const rendering = current
      if (rendering?.owner === owner) {
        const phases = (rendering.phaseUpdates ??= new Map())
        const updates = phases.get(queue)
        if (updates) updates.push(action)
        else phases.set(queue, [action])
        rendering.rerender = true
      } else if (owner.mounted) {
        // react's eager state: an idle setState that keeps the rendered value schedules nothing.
        // updater functions wait for the render bailout, so none runs outside render.
        if (
          reducer === applyState &&
          typeof action !== 'function' &&
          !owner.lane &&
          !queue.pending.length &&
          Object.is(action, queue.rendered)
        )
          return
        const lane =
          (acceptsLane ? forcedLane : undefined) ??
          (owner.hidden ? Transition : priority())
        const update = { lane, value: action }
        queue.pending.push(update)
        owner.pendingStateUpdates++
        schedule(owner, lane, kind, update)
      }
    })
  // an update-free render keeps the previous record; most renders consume no queue.
  const hook: State =
    previous && value === previous.value ? previous : { kind: 'state', value, dispatch }
  frame.hooks[index] = hook
  return hook
}

function useReducer(
  reducer: (state: unknown, action: unknown) => unknown,
  initial: unknown,
  init?: (value: unknown) => unknown,
) {
  const { value, dispatch } = useQueue(initial, reducer, 'useReducer', init)
  return [value.state, dispatch]
}

function applyState(state: unknown, update: unknown): unknown {
  return typeof update === 'function' ? update(state) : update
}

function initializeState(initial: unknown) {
  return typeof initial === 'function' ? initial() : initial
}

function useState(initial: unknown) {
  const { value, dispatch } = useQueue(initial, applyState, 'useState', initializeState)
  return [value.state, dispatch]
}

function useStable(create: () => unknown): unknown {
  const frame = active()
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== 'stable') throw new Error('Hook order changed')
  const hook = previous ?? { kind: 'stable', value: create() }
  frame.hooks[index] = hook
  return hook.value
}

function useMemo(create: () => unknown, deps?: Dependencies): unknown {
  const frame = active()
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== 'memo') throw new Error('Hook order changed')
  const hook: Memo =
    previous && !frame.refreshing && sameDeps(previous.deps, deps)
      ? previous
      : { kind: 'memo', deps, value: create() }
  frame.hooks[index] = hook
  return hook.value
}

function useEffectPhase(kind: Effect['kind'], create: EffectCreate, deps: Dependencies) {
  const frame = active()
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== kind) throw new Error('Hook order changed')
  const changed =
    !previous || previous.changed || !!frame.refreshing || !sameDeps(previous.deps, deps)
  frame.effects = true
  // an unchanged effect keeps its record (and pending create) as committed.
  frame.hooks[index] =
    previous && !changed
      ? previous
      : { kind, deps, create, cleanup: previous?.cleanup ?? null, changed }
}

export function attachRef(ref: unknown, value: unknown): (() => void) | null {
  if (typeof ref === 'function') {
    const cleanup: unknown = ref(value)
    return typeof cleanup === 'function'
      ? () => {
          cleanup()
        }
      : () => {
          ref(null)
        }
  }
  if (typeof ref === 'object' && ref !== null && 'current' in ref) {
    ref.current = value
    return () => {
      ref.current = null
    }
  }
  return null
}

function readContextHook(context: object): unknown {
  const frame = active()
  const value = frame.read(context)
  ;(frame.contexts ??= []).push({ context, value })
  return value
}

export function matchesExternalSnapshot(getSnapshot: () => unknown, value: unknown) {
  try {
    return Object.is(value, getSnapshot())
  } catch {
    return false
  }
}

class Store {
  constructor(
    private getSnapshot: () => unknown,
    private value: unknown,
  ) {}

  update(getSnapshot: () => unknown, value: unknown) {
    this.getSnapshot = getSnapshot
    this.value = value
  }

  isCurrent() {
    return matchesExternalSnapshot(this.getSnapshot, this.value)
  }
}

function useSyncExternalStore<T>(
  subscribe: (listener: () => void) => () => void,
  getSnapshot: () => T,
  getServerSnapshot?: () => T,
): T {
  const frame = active()
  const { owner, refreshStore } = frame
  const value = frame.hydrating && getServerSnapshot ? getServerSnapshot() : getSnapshot()
  const {
    value: { queue },
    dispatch: refresh,
  } = useQueue(
    0,
    (version) => Number(version) + 1,
    'useSyncExternalStore',
    undefined,
    true,
  )
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== 'store') throw new Error('Hook order changed')
  const store = previous?.store ?? new Store(getSnapshot, value)
  frame.hooks[index] =
    previous && Object.is(previous.value, value)
      ? previous
      : { kind: 'store', store, value }
  if (!frame.hydrating)
    frame.verify(getSnapshot, value, previous ? previous.value : value)
  useEffectPhase(
    'passive',
    () =>
      subscribe(() => {
        if ((!refreshStore && queue.pending.length) || store.isCurrent()) return
        if (refreshStore) refreshStore(owner)
        else refresh(undefined, Urgent)
      }),
    [subscribe],
  )
  useEffectPhase(
    'passive',
    () => {
      store.update(getSnapshot, value)
      if (!store.isCurrent()) {
        if (refreshStore) refreshStore(owner)
        else refresh(undefined, Urgent)
      }
    },
    [subscribe, getSnapshot, value],
  )
  return value
}

function useDeferredValue(value: unknown, initialValue?: unknown): unknown {
  const frame = active()
  const index = frame.index++
  const previous = frame.previous[index]
  if (previous && previous.kind !== 'deferred') throw new Error('Hook order changed')
  const deferred =
    frame.lane === Transition
      ? value
      : previous
        ? previous.value
        : initialValue === undefined
          ? value
          : initialValue
  if (!Object.is(deferred, value))
    frame.schedule(frame.owner, Transition, 'useDeferredValue')
  frame.hooks[index] =
    previous && Object.is(previous.value, deferred)
      ? previous
      : { kind: 'deferred', value: deferred }
  return deferred
}

const emptyOptimisticActions: readonly unknown[] = []

class EffectEvent {
  constructor(public call: (...args: unknown[]) => unknown) {}

  invoke = (...args: unknown[]): unknown => {
    if (current) throw new Error('An Effect Event cannot be called during render')
    return this.call(...args)
  }
}

const dispatcher = {
  useState,
  useReducer,
  useMemo,
  useCallback: <T>(callback: T, deps: Dependencies) => useMemo(() => callback, deps),
  useRef: <T>(value: T) => useStable(() => ({ current: value })),
  useId: () => useStable(active().id),
  useContext: readContextHook,
  useEffect: (create: EffectCreate, deps: Dependencies) =>
    useEffectPhase('passive', create, deps),
  useLayoutEffect: (create: EffectCreate, deps: Dependencies) =>
    useEffectPhase('layout', create, deps),
  useInsertionEffect: (create: EffectCreate, deps: Dependencies) =>
    useEffectPhase('insertion', create, deps),
  useEffectEvent(call: (...args: unknown[]) => unknown) {
    const event = useStable(() => new EffectEvent(call))
    if (!(event instanceof EffectEvent)) throw new Error('Invalid Effect Event')
    useEffectPhase(
      'insertion',
      () => {
        event.call = call
      },
      [event, call],
    )
    return event.invoke
  },
  useImperativeHandle(ref: unknown, create: () => unknown, deps: Dependencies) {
    useEffectPhase(
      'layout',
      () => attachRef(ref, create()) ?? undefined,
      deps == null ? deps : [...deps, ref],
    )
  },
  useSyncExternalStore,
  useDeferredValue,
  useDebugValue() {},
  use(value: unknown): unknown {
    if (typeof value === 'object' && value !== null && reactType(value) === ContextType)
      return readContextHook(value)
    if (isThenable(value)) return readThenable(value)
    throw new Error('Invalid argument to use()')
  },
  useMemoCache(size: number): unknown[] {
    const frame = active()
    const index = frame.index++
    const previous = frame.previous[index]
    if (previous && previous.kind !== 'cache') throw new Error('Hook order changed')
    if (frame.retry && previous) {
      frame.hooks[index] = previous
      return previous.value
    }
    let value: unknown[]
    if (!previous || frame.refreshing) {
      // v8's Array.prototype.fill takes a slow path on a fresh holey array; this loop stays inline.
      value = new Array<unknown>(size)
      for (let slot = 0; slot < size; slot++) value[slot] = memoCacheSentinel
    } else if (previous.spare && previous.spare.length === previous.value.length) {
      // only the draft buffer can be written before a commit.
      const committed = previous.value
      value = previous.spare
      for (let slot = 0; slot < committed.length; slot++) value[slot] = committed[slot]
    } else value = previous.value.slice()
    frame.hooks[index] = { kind: 'cache', value, spare: previous?.value ?? null }
    return value
  },
  useTransition() {
    const { value, dispatch } = useQueue(
      0,
      (state, update) =>
        typeof update === 'function' ? update() : Number(state) + Number(update),
      'useTransition',
      undefined,
      true,
    )
    const start = useStable(() => (action: () => void | PromiseLike<void>) => {
      dispatch(1, Urgent)
      startTransition(() => {
        const finish = () => dispatch(-1, Transition)
        const fail = (error: unknown) =>
          dispatch(() => {
            throw error
          }, Transition)
        let result: void | PromiseLike<void>
        try {
          result = action()
        } catch (error) {
          fail(error)
          return
        }
        if (isThenable(result)) return Promise.resolve(result).then(finish, fail)
        finish()
      })
    })
    return [Number(value.state) > 0, start]
  },
  useActionState(
    action: (state: unknown, payload: unknown) => unknown,
    initial: unknown,
  ) {
    const state = useQueue(initial, applyState, 'useActionState', undefined, true)
    const pending = useQueue(
      0,
      (count, change) => Number(count) + Number(change),
      'useActionState',
      undefined,
      true,
    )
    const controller = useStable(
      () => new ActionState(initial, action, state.dispatch, pending.dispatch),
    )
    if (!(controller instanceof ActionState)) throw new Error('Invalid action state')
    useEffectPhase(
      'layout',
      () => {
        controller.action = action
      },
      [controller, action],
    )
    return [state.value.state, controller.enqueue, Number(pending.value.state) > 0]
  },
  useOptimistic(passthrough: unknown, reduce = applyState) {
    const { value, dispatch } = useQueue(
      emptyOptimisticActions,
      (state, update) => {
        const actions = Array.isArray(state) ? state.filter(isOptimistic) : []
        if (isOptimistic(update)) return [...actions, update]
        return actions.filter((entry) => entry.token !== update)
      },
      'useOptimistic',
      undefined,
      true,
    )
    const apply = useStable(() => (action: unknown) => {
      const token = {}
      dispatch({ action, token }, Urgent)
      onTransitionDone(() => dispatch(token, Transition))
    })
    const actions = Array.isArray(value.state) ? value.state.filter(isOptimistic) : []
    return [
      actions.reduce((state, entry) => reduce(state, entry.action), passthrough),
      apply,
    ]
  },
}

export function defaultContextValue(context: object): unknown {
  return readGetter(context, '_currentValue')
}

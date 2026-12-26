import {
  commitQueue,
  createQueue,
  Transition,
  updateQueue,
  type Lane,
  type QueueState,
  type Update,
} from './lanes'
import type { Owner } from './hooks'
import type { HostProps } from './hostContract'

type ClassInstance = {
  props?: unknown
  state?: unknown
  context?: unknown
  updater?: unknown
  render(): unknown
  componentDidMount?(): void
  getSnapshotBeforeUpdate?(props: unknown, state: unknown): unknown
  componentDidUpdate?(props: unknown, state: unknown, snapshot: unknown): void
  componentWillUnmount?(): void
  componentDidCatch?(error: unknown, info: { componentStack: string }): void
}

type ClassUpdate = {
  value: unknown
  callback: (() => void) | null
}

export type CapturedError = { error: unknown; componentStack: string }

export type ClassState = {
  instance: ClassInstance
  queue: QueueState<unknown, ClassUpdate>
  callbacks: (() => void)[]
  props: HostProps
  state: unknown
  context: unknown
  caught: CapturedError | null
  boundary: boolean
  connected: boolean
}

function isClassInstance(value: unknown): value is ClassInstance {
  return (
    typeof value === 'object' &&
    value !== null &&
    'render' in value &&
    typeof value.render === 'function'
  )
}

export function isClassComponent(type: unknown): type is Function {
  if (typeof type !== 'function') return false
  const prototype: unknown = type.prototype
  return (
    typeof prototype === 'object' && prototype !== null && 'isReactComponent' in prototype
  )
}

function merge(state: unknown, partial: unknown): unknown {
  return typeof partial === 'object' && partial !== null
    ? { ...(typeof state === 'object' ? state : {}), ...partial }
    : state
}

export function renderClass(
  type: Function,
  props: HostProps,
  context: unknown,
  previous: ClassState | null,
  caught: CapturedError | null,
  lane: Lane,
  owner: Owner,
  priority: () => Lane,
  schedule: (owner: Owner, lane: Lane, hook: null, update: Update<unknown>) => void,
) {
  const instance: unknown =
    previous?.instance ?? Reflect.construct(type, [props, context])
  if (!isClassInstance(instance)) throw new Error('Invalid React class component')
  const committedQueue =
    previous?.queue ?? createQueue<unknown, ClassUpdate>(instance.state ?? null)
  if (!previous) {
    function enqueue(_instance: unknown, value: unknown, callback: unknown) {
      if (!owner.mounted) return
      const lane = owner.hidden ? Transition : priority()
      const update = {
        lane,
        value: {
          value,
          callback:
            typeof callback === 'function'
              ? () => {
                  callback.call(instance)
                }
              : null,
        },
      }
      committedQueue.queue.pending.push(update)
      schedule(owner, lane, null, update)
    }
    instance.updater = {
      enqueueSetState: enqueue,
      enqueueForceUpdate: (_instance: unknown, callback: unknown) =>
        enqueue(instance, null, callback),
      isMounted: () => owner.mounted,
    }
  }
  const callbacks: (() => void)[] = previous?.callbacks.slice() ?? []
  const queue = updateQueue(committedQueue, lane, (state, update) => {
    if (update.callback) callbacks.push(update.callback)
    return merge(
      state,
      typeof update.value === 'function'
        ? update.value.call(instance, state, props)
        : update.value,
    )
  })
  let state = queue.state
  if (
    caught &&
    'getDerivedStateFromError' in type &&
    typeof type.getDerivedStateFromError === 'function'
  ) {
    state = merge(state, type.getDerivedStateFromError(caught.error))
  } else if (
    'getDerivedStateFromProps' in type &&
    typeof type.getDerivedStateFromProps === 'function'
  ) {
    state = merge(state, type.getDerivedStateFromProps(props, state))
  }
  const previousProps = instance.props
  const previousState = instance.state
  const previousContext = instance.context
  let children: unknown
  instance.props = props
  instance.state = state
  instance.context = context
  try {
    children = caught && !('getDerivedStateFromError' in type) ? null : instance.render()
  } finally {
    instance.props = previousProps
    instance.state = previousState
    instance.context = previousContext
  }
  const record: ClassState = {
    instance,
    queue: { ...queue, state, baseState: queue.base.length ? queue.baseState : state },
    callbacks,
    props,
    state,
    context,
    caught,
    connected: previous?.connected ?? false,
    boundary:
      ('getDerivedStateFromError' in type &&
        typeof type.getDerivedStateFromError === 'function') ||
      typeof instance.componentDidCatch === 'function',
  }
  return { record, children }
}

export function commitClass(state: ClassState) {
  commitQueue(state.queue)
  state.instance.props = state.props
  state.instance.state = state.state
  state.instance.context = state.context
}

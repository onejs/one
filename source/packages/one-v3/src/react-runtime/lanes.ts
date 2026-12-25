export const Urgent = 1
export const Transition = 2
export const Store = 4
export const Default = 8
// takes the default updates made while others render, and the other way round, so a render
// finishes with the state it began with
export const OtherDefault = 16
export const anyDefault = Default | OtherDefault
export type DefaultLane = typeof Default | typeof OtherDefault
export type Lane = typeof Urgent | typeof Transition | typeof Store | DefaultLane

export function laneRecord(): Record<Lane, number> {
  return { [Urgent]: 0, [Transition]: 0, [Store]: 0, [Default]: 0, [OtherDefault]: 0 }
}

export function isDefault(lane: Lane): lane is DefaultLane {
  return lane === Default || lane === OtherDefault
}

export function otherDefault(lane: DefaultLane): DefaultLane {
  return lane === Default ? OtherDefault : Default
}

type Update<T> = { lane: Lane | 0; value: T }

export type Queue<T> = {
  pending: Update<T>[]
  rendered: unknown
}

export type QueueState<S, T> = {
  queue: Queue<T>
  state: S
  baseState: S
  base: readonly Update<T>[]
  consumed: number
}

const noUpdates: readonly Update<never>[] = []

export function createQueue<S, T>(state: S): QueueState<S, T> {
  return {
    queue: { pending: [], rendered: state },
    state,
    baseState: state,
    base: noUpdates,
    consumed: 0,
  }
}

export function updateQueue<S, T>(
  previous: QueueState<S, T>,
  lane: Lane,
  apply: (state: S, update: T) => S,
): QueueState<S, T> {
  const { base, queue } = previous
  const consumed = queue.pending.length
  if (!base.length && !consumed) return previous
  let state = previous.baseState
  let baseState = state
  // most renders apply every pending update; only a skipped lane needs the replay list.
  let remaining: Update<T>[] | null = null
  for (let i = 0; i < base.length + consumed; i++) {
    const update = i < base.length ? base[i]! : queue.pending[i - base.length]!
    if (update.lane !== 0 && update.lane !== lane) {
      if (!remaining) {
        baseState = state
        remaining = []
      }
      remaining.push(update)
    } else {
      state = apply(state, update.value)
      if (remaining) remaining.push({ lane: 0, value: update.value })
    }
  }
  return {
    queue,
    state,
    baseState: remaining ? baseState : state,
    base: remaining ?? noUpdates,
    consumed,
  }
}

export function commitQueue<S, T>(state: QueueState<S, T>) {
  const { consumed, queue } = state
  if (!consumed) return
  if (consumed === queue.pending.length) queue.pending.length = 0
  else queue.pending.splice(0, consumed)
  state.consumed = 0
}

import { startTransition } from 'react'
import { Transition, Urgent, type Lane } from './lanes'
import { getInternals, isThenable } from './reactBridge'

type Action = (state: unknown, payload: unknown) => unknown
type Dispatch = (value: unknown, lane?: Lane) => void
type PendingAction = { payload: unknown; finish: (() => void) | null }

export class ActionState {
  private queue: PendingAction[] = []
  private running = false

  constructor(
    private state: unknown,
    public action: Action,
    private dispatch: Dispatch,
    private pending: Dispatch,
  ) {}

  enqueue = (payload: unknown) => {
    const scope = getInternals().T
    let finish: (() => void) | null = null
    if (typeof scope === 'object' && scope !== null) {
      const completion = trackTransition(scope)
      completion.pending++
      this.pending(1, Urgent)
      finish = () => {
        this.pending(-1, Transition)
        completion.pending--
        flushCompletion(completion)
      }
    }
    this.queue.push({ payload, finish })
    this.run()
  }

  private run() {
    const next = this.queue[0]
    if (this.running || !next) return
    this.running = true
    const action = this.action
    const invoke = () => {
      const lane = next.finish ? Transition : Urgent
      const resolve = (state: unknown) => {
        this.state = state
        this.dispatch(() => state, lane)
        next.finish?.()
        this.queue.shift()
        this.running = false
        this.run()
      }
      const reject = (error: unknown) => {
        this.dispatch(() => {
          throw error
        }, lane)
        for (const queued of this.queue) queued.finish?.()
        this.queue = []
        this.running = false
      }
      try {
        const result = action(this.state, next.payload)
        if (isThenable(result)) return Promise.resolve(result).then(resolve, reject)
        resolve(result)
      } catch (error) {
        reject(error)
      }
    }
    if (next.finish) startTransition(invoke)
    else void invoke()
  }
}

type Optimistic = { action: unknown; token: object }
export function isOptimistic(value: unknown): value is Optimistic {
  return (
    typeof value === 'object' &&
    value !== null &&
    'action' in value &&
    'token' in value &&
    typeof value.token === 'object' &&
    value.token !== null
  )
}

type TransitionCompletion = {
  ended: boolean
  pending: number
  callbacks: (() => void)[]
}

const completions = new WeakMap<object, TransitionCompletion>()

export function onTransitionDone(callback: () => void) {
  const transition = getInternals().T
  if (typeof transition !== 'object' || transition === null) {
    queueMicrotask(callback)
    return
  }
  trackTransition(transition).callbacks.push(callback)
}

function flushCompletion(completion: TransitionCompletion) {
  if (completion.ended && completion.pending === 0)
    for (const run of completion.callbacks.splice(0)) run()
}

function trackTransition(transition: object): TransitionCompletion {
  const existing = completions.get(transition)
  if (existing) return existing
  const completion: TransitionCompletion = { ended: false, pending: 0, callbacks: [] }
  completions.set(transition, completion)
  const internals = getInternals()
  const previous = internals.S
  let observed = false
  const finish = () => {
    completion.ended = true
    flushCompletion(completion)
  }
  const listener = (scope: unknown, result: unknown) => {
    if (scope === transition) {
      observed = true
      if (internals.S === listener) internals.S = previous
      if (isThenable(result)) Promise.resolve(result).then(finish, finish)
      else finish()
    }
    if (typeof previous === 'function') previous(scope, result)
  }
  internals.S = listener
  queueMicrotask(() => {
    if (observed) return
    if (internals.S === listener) internals.S = previous
    finish()
  })
  return completion
}

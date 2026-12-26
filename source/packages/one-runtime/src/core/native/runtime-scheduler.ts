const SchedulerOp = {
  Schedule: 10,
  Cancel: 11,
  Latest: 12,
  Pending: 13,
  Arm: 14,
  Restart: 15,
  Begin: 17,
  Expired: 18,
  Finish: 19,
  DelayToFrame: 20,
  Yield: 21,
  Priority: 22,
} as const

export type SchedulerPolicy = (op: number, a: number, b: number, c: number) => number

const ImmediatePriority: 1 = 1
const UserBlockingPriority: 2 = 2
const NormalPriority: 3 = 3
const LowPriority: 4 = 4
const IdlePriority: 5 = 5

type SchedulerPriority =
  | typeof ImmediatePriority
  | typeof UserBlockingPriority
  | typeof NormalPriority
  | typeof LowPriority
  | typeof IdlePriority

type TaskCallback = (didUserCallbackTimeout: boolean) => unknown

// a task that returns a function keeps its place in the queue with that
// function as its continuation.
function isTaskCallback(value: unknown): value is TaskCallback {
  return typeof value === 'function'
}

interface RuntimeSchedulerTask {
  readonly id: number
}

declare global {
  var nativeRuntimeScheduler: unknown
  var __peachSchedulerPolicy: SchedulerPolicy | undefined
  // whether react's turn in the frame under way is still to come
  var __peachFrameTakesUpdates: (() => boolean) | undefined
}

export function installRuntimeScheduler() {
  const policy = globalThis.__peachSchedulerPolicy
  if (policy)
    globalThis.nativeRuntimeScheduler ??=
      createRuntimeScheduler(policy).nativeRuntimeScheduler
}

// updates made outside input render once a frame: in the frame that is under way, while
// react's turn in it is still to come, or else in the next one
export function renderWithFrame(render: () => void) {
  if (globalThis.__peachFrameTakesUpdates?.()) render()
  else requestAnimationFrame(render)
}

// start each slice on a host timer so React cannot starve input. tasks
// within the slice keep React Native's microtask checkpoint.
export function createRuntimeScheduler(
  policy: SchedulerPolicy,
  frameWork?: { begin(): number; end(start: number): void },
) {
  const nativeSetTimeout = globalThis.setTimeout.bind(globalThis)
  const nativeClearTimeout = globalThis.clearTimeout.bind(globalThis)
  const nativeQueueMicrotask = globalThis.queueMicrotask.bind(globalThis)
  const callbacks = new Map<number, TaskCallback>()
  const hostNow = performance.now.bind(performance)
  const now = () => performance.now()
  let queueDrainedListener: (() => void) | null = null
  // reconciler checks shouldYield on every fiber visit; stride the double host bridge
  // (performance.now + schedulerPolicy) inside an active slice while immediately checking
  // whenever a new callback is scheduled.
  let activeDepth = 0
  let yieldChecks = 0
  let queueChanged = false
  let yielded = false
  let deferredWake:
    | { generation: number; timer: ReturnType<typeof setTimeout> }
    | undefined

  function clearDeferredWake() {
    if (!deferredWake) return
    nativeClearTimeout(deferredWake.timer)
    deferredWake = undefined
  }

  const schedulerChannel =
    typeof MessageChannel === 'function' ? new MessageChannel() : null
  if (schedulerChannel) {
    schedulerChannel.port1.onmessage = (event: MessageEvent) => {
      const generation: unknown = event.data
      if (typeof generation === 'number') runEventLoop(generation, hostNow())
    }
    for (const port of [schedulerChannel.port1, schedulerChannel.port2]) {
      const unref: unknown = Reflect.get(port, 'unref')
      if (typeof unref === 'function') Reflect.apply(unref, port, [])
    }
  }

  function postEventLoop(generation: number, delay = 0) {
    if (generation < 0) return
    clearDeferredWake()
    if (delay > 0) {
      deferredWake = {
        generation,
        timer: nativeSetTimeout(() => {
          deferredWake = undefined
          runEventLoop(generation, hostNow())
        }, delay),
      }
    } else if (schedulerChannel) {
      schedulerChannel.port2.postMessage(generation)
    } else nativeSetTimeout(() => runEventLoop(generation, hostNow()), 0)
  }

  function getRuntimeSchedulerLatestTaskId(): number {
    return policy(SchedulerOp.Latest, 0, 0, 0)
  }

  function hasRuntimeSchedulerTasksThrough(taskId: number): boolean {
    return !!policy(SchedulerOp.Pending, taskId, 0, 0)
  }

  function setRuntimeSchedulerQueueDrainedListener(listener: (() => void) | null) {
    queueDrainedListener = listener
  }

  function runEventLoop(generation: number, sliceStart: number, notifyDrained = true) {
    const id = policy(SchedulerOp.Begin, generation, sliceStart, notifyDrained ? 1 : 0)
    if (id === -2) {
      postEventLoop(generation, policy(SchedulerOp.DelayToFrame, 0, 0, 0))
      return
    }
    if (id < 0) return
    let completion: number
    if (id) {
      const callback = callbacks.get(id)!
      callbacks.delete(id)
      let continuation = false
      const workStart = frameWork?.begin()
      const prevYielded = yielded
      activeDepth += 1
      yieldChecks = 0
      queueChanged = false
      yielded = false
      try {
        const result = callback(!!policy(SchedulerOp.Expired, now(), 0, 0))
        if (isTaskCallback(result)) {
          callbacks.set(id, result)
          continuation = true
        }
      } catch (error) {
        nativeSetTimeout(() => {
          throw error
        }, 0)
      } finally {
        activeDepth -= 1
        yielded = prevYielded
        if (frameWork && workStart !== undefined) frameWork.end(workStart)
        completion = policy(
          SchedulerOp.Finish,
          generation,
          continuation ? 3 : 1,
          hostNow(),
        )
        if (completion & 1) callbacks.delete(id)
      }
    } else completion = policy(SchedulerOp.Finish, generation, 0, hostNow())
    const next = (completion >> 1) - 1
    if (next === 0) {
      if (notifyDrained) queueDrainedListener?.()
    } else if (next === 1) {
      nativeQueueMicrotask(() => runEventLoop(generation, NaN))
    } else if (next === 2) {
      postEventLoop(generation)
    }
  }

  function resumeRuntimeScheduler() {
    postEventLoop(policy(SchedulerOp.Restart, 0, 0, 0))
  }

  function flushRuntimeSchedulerTasks(): void {
    const generation = policy(SchedulerOp.Restart, 0, 0, 0)
    clearDeferredWake()
    if (generation >= 0) runEventLoop(generation, hostNow(), false)
  }

  const nativeRuntimeScheduler = {
    unstable_ImmediatePriority: ImmediatePriority,
    unstable_UserBlockingPriority: UserBlockingPriority,
    unstable_NormalPriority: NormalPriority,
    unstable_LowPriority: LowPriority,
    unstable_IdlePriority: IdlePriority,
    unstable_scheduleCallback(priority: SchedulerPriority, callback: TaskCallback) {
      const id = policy(SchedulerOp.Schedule, priority, now(), 0)
      callbacks.set(id, callback)
      queueChanged = true
      postEventLoop(
        priority <= UserBlockingPriority && deferredWake
          ? deferredWake.generation
          : policy(SchedulerOp.Arm, 0, 0, 0),
      )
      return { id } satisfies RuntimeSchedulerTask
    },
    unstable_cancelCallback(task: RuntimeSchedulerTask) {
      callbacks.delete(task.id)
      policy(SchedulerOp.Cancel, task.id, 0, 0)
    },
    unstable_shouldYield() {
      if (activeDepth > 0) {
        if (yielded) return true
        if (!queueChanged && (++yieldChecks & 15) !== 0) return false
        queueChanged = false
        yielded = !!policy(SchedulerOp.Yield, hostNow(), 0, 0)
        return yielded
      }
      return !!policy(SchedulerOp.Yield, hostNow(), 0, 0)
    },
    unstable_requestPaint() {},
    unstable_now: now,
    unstable_getCurrentPriorityLevel() {
      return policy(SchedulerOp.Priority, 0, 0, 0)
    },
  }

  return {
    nativeRuntimeScheduler,
    getRuntimeSchedulerLatestTaskId,
    hasRuntimeSchedulerTasksThrough,
    setRuntimeSchedulerQueueDrainedListener,
    resumeRuntimeScheduler,
    flushRuntimeSchedulerTasks,
  }
}

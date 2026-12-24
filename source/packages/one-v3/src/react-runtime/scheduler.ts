import type { RuntimeScheduler, Work } from './hostContract'

// a turn of work, and how long the host gives it
type Turn = (timedOut: boolean, milliseconds?: number) => Turn | void

type NativeScheduler = {
  unstable_NormalPriority: number
  unstable_scheduleCallback(priority: number, turn: Turn): object
  unstable_cancelCallback(task: object): void
  unstable_shouldYield(): boolean
}

function isNativeScheduler(value: unknown): value is NativeScheduler {
  return (
    typeof value === 'object' &&
    value !== null &&
    'unstable_NormalPriority' in value &&
    typeof value.unstable_NormalPriority === 'number' &&
    'unstable_scheduleCallback' in value &&
    typeof value.unstable_scheduleCallback === 'function' &&
    'unstable_cancelCallback' in value &&
    typeof value.unstable_cancelCallback === 'function' &&
    'unstable_shouldYield' in value &&
    typeof value.unstable_shouldYield === 'function'
  )
}

type Task = { id: number; expires: number; work: Work | undefined }

function precedes(a: Task, b: Task) {
  return a.expires < b.expires || (a.expires === b.expires && a.id < b.id)
}

export function runtimeScheduler(
  native: unknown,
  scheduleTurn?: (flush: () => void) => void,
): RuntimeScheduler {
  if (isNativeScheduler(native)) {
    let nativeYieldChecks = 0
    let turnEnd = 0
    const turn =
      (work: Work): Turn =>
      (timedOut, milliseconds = 0) => {
        turnEnd = performance.now() + milliseconds
        const rest = work(timedOut)
        return rest && turn(rest)
      }
    return {
      schedule(work) {
        const task = native.unstable_scheduleCallback(
          native.unstable_NormalPriority,
          turn(work),
        )
        return () => native.unstable_cancelCallback(task)
      },
      // react asks after every unit of work; a host call each time costs more than the work.
      shouldYield: (ranAppCode) =>
        ((ranAppCode && performance.now() >= turnEnd) ||
          (++nativeYieldChecks & 7) === 0) &&
        native.unstable_shouldYield(),
    }
  }

  const queue: Task[] = []
  let nextId = 0
  let pending = false
  let deadline = 0
  let frameEnd = 0
  // renders ask once per fiber; reading the clock that often costs more than the fibers between reads.
  let yieldChecks = 0
  let channel: MessageChannel | undefined
  let timer: ReturnType<typeof setInterval> | undefined
  const nodeHost = typeof process !== 'undefined' && process.release?.name === 'node'
  const post = scheduleTurn ? () => scheduleTurn(flush) : postHostTurn

  function postHostTurn(activate = false) {
    // a port wakes an idle host promptly. reposting it on bun can starve timers,
    // and embedded setImmediate can be a microtask, so continue on timer turns.
    if ((nodeHost && !activate) || typeof MessageChannel === 'undefined') {
      timer ??= setInterval(flush, 0)
      return
    }
    if (!channel) {
      channel = new MessageChannel()
      channel.port1.onmessage = flush
    }
    if (activate && 'ref' in channel.port1 && typeof channel.port1.ref === 'function')
      channel.port1.ref()
    channel.port2.postMessage(null)
  }

  function pop() {
    const last = queue.pop()
    if (!last || !queue.length) return
    let index = 0
    while (index * 2 + 1 < queue.length) {
      let child = index * 2 + 1
      if (queue[child + 1] && precedes(queue[child + 1], queue[child])) child++
      if (!precedes(queue[child], last)) break
      queue[index] = queue[child]
      index = child
    }
    queue[index] = last
  }

  function flush() {
    frameEnd = performance.now() + 5
    try {
      while (queue.length) {
        const task = queue[0]
        const work = task.work
        if (work) {
          const now = performance.now()
          const timedOut = task.expires <= now
          if (!timedOut && now >= frameEnd) break
          deadline = now + 4
          task.work = undefined
          const continuation = work(timedOut)
          if (continuation) {
            task.work = continuation
            break
          }
        }
        pop()
      }
    } finally {
      if (queue.length) post()
      else {
        pending = false
        if (timer !== undefined) {
          clearInterval(timer)
          timer = undefined
        }
        const port = channel?.port1
        if (port && 'unref' in port && typeof port.unref === 'function') port.unref()
      }
    }
  }

  return {
    schedule(work) {
      const task: Task = { id: nextId++, expires: performance.now() + 5000, work }
      let index = queue.length
      queue.push(task)
      while (index > 0) {
        const parent = (index - 1) >>> 1
        if (!precedes(task, queue[parent])) break
        queue[index] = queue[parent]
        index = parent
      }
      queue[index] = task
      if (!pending) {
        pending = true
        post(true)
      }
      return () => {
        task.work = undefined
      }
    },
    shouldYield: (ranAppCode) =>
      (ranAppCode || (++yieldChecks & 15) === 0) &&
      performance.now() >= Math.min(deadline, frameEnd),
  }
}

export const scheduler = /* @__PURE__ */ runtimeScheduler(null)

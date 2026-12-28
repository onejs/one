import { setImmediate } from 'node:timers/promises'

const frameMs = 1000 / 60
const frameToleranceMs = 1e-9
const epoch = Date.UTC(2025, 0, 1)
const workLimit = 10000

type Job = { id: number; at: number; run: () => void; interval?: number; frame?: boolean }

export function virtualClock({ waitForDeferredTimers = true } = {}) {
  let time = 0
  let nextId = 0
  let pending = false
  const jobs = new Map<number, Job>()
  const schedule = (at: number, run: () => void, interval?: number, frame?: boolean) => {
    const id = ++nextId
    jobs.set(id, { id, at, run, interval, frame })
    return id
  }
  const cancel = (id: number) => void jobs.delete(Number(id))
  const nextFrame = () => (Math.floor((time + frameToleranceMs) / frameMs) + 1) * frameMs
  const timer =
    (repeat: boolean) =>
    (run: (...args: unknown[]) => void, delay = 0, ...args: unknown[]) => {
      const ms = Math.max(repeat ? 1 : 0, Number(delay) || 0)
      return schedule(time + ms, () => run(...args), repeat ? ms : undefined)
    }
  const now = () => time
  const clockDate = new Proxy(Date, {
    apply: () => new Date(epoch + time).toString(),
    construct: (date, args) =>
      Reflect.construct(date, args.length ? args : [epoch + time]),
    get: (date, key, receiver) =>
      key === 'now' ? () => Math.floor(epoch + time) : Reflect.get(date, key, receiver),
  })
  const frame = (run: (ms: number) => void) =>
    schedule(nextFrame(), () => run(time), undefined, true)
  const globals = {
    Date: clockDate,
    performance: { now, timeOrigin: epoch },
    setTimeout: timer(false),
    clearTimeout: cancel,
    setInterval: timer(true),
    clearInterval: cancel,
    requestAnimationFrame: frame,
    cancelAnimationFrame: cancel,
  }
  let onFrame: ((time: number) => void) | undefined
  let coreFrame: (() => number) | undefined

  async function runUntil(end: number, settle?: number) {
    if (pending) throw new Error('Await the previous clock operation')
    pending = true
    try {
      // let promise continuations and React's scheduler finish each task turn
      await setImmediate()
      for (let work = 0; work < workLimit; work++) {
        const due = [...jobs.values()]
          .filter((job) => settle === undefined || job.interval === undefined)
          .sort((a, b) => a.at - b.at || a.id - b.id)[0]
        const paint = coreFrame?.() ?? Infinity
        const at = Math.min(due?.at ?? Infinity, paint)
        if (at > end + frameToleranceMs || !Number.isFinite(at)) {
          if (
            settle !== undefined &&
            Number.isFinite(at) &&
            (waitForDeferredTimers ||
              Number.isFinite(paint) ||
              [...jobs.values()].some((job) => job.frame))
          ) {
            throw new Error(`The app did not settle within ${settle} virtual ms`)
          }
          if (settle === undefined) time = Math.max(time, end)
          return
        }
        time = Math.max(time, at)
        if (due && due.at <= paint) {
          if (due.interval === undefined) jobs.delete(due.id)
          else due.at = time + due.interval
          due.run()
          if (due.frame) {
            for (const job of jobs.values()) {
              if (job.frame && job.at === at) {
                jobs.delete(job.id)
                job.run()
              }
            }
            onFrame?.(time)
          }
        } else {
          onFrame?.(time)
        }
        await setImmediate()
      }
      throw new Error('Virtual clock exceeded its task limit')
    } finally {
      pending = false
    }
  }

  return {
    now,
    globals,
    frames(tick: (ms: number) => void, deadline: () => number) {
      onFrame = tick
      coreFrame = () => {
        const next = deadline()
        return Number.isFinite(next) && next >= 0
          ? Math.max(
              nextFrame(),
              Math.ceil((next - frameToleranceMs) / frameMs) * frameMs,
            )
          : Infinity
      }
    },
    async advance(ms: number) {
      if (!Number.isFinite(ms) || ms < 0)
        throw new RangeError('Advance by finite, nonnegative milliseconds')
      await runUntil(time + ms)
    },
    settle: ({ timeoutMs = 5000 }: { timeoutMs?: number } = {}) =>
      runUntil(time + timeoutMs, timeoutMs),
  }
}

// host-wide admission for playwright chromium launches. every launcher on a
// machine (agents' probes, simulator hosts, captures, tests) shares one queue,
// so a burst of sessions waits its turn instead of piling GPU chromes onto the
// box until it swap-thrashes. queue waits belong to the caller's run budget,
// before capture startup deadlines, and must be cancelled with that caller.
//
// each launch (or detox file's sequential launches) reserves one ticket named
// `<pid>-<start>-<random>` in a fixed
// directory, then waits until its ticket ranks inside the limit among live
// tickets ordered by creation time. a ticket is released when the browser
// closes or the process exits; a ticket whose process died (SIGKILL) is pruned
// by the next waiter. the ranking is a fair FIFO without a lock: tickets only
// ever leave from ahead of a waiter, never cut in front of it. the simulator bridge
// reads the same queue to free an idle sim's slot only while a launch waits.
//
// long-lived service holders (demo boards, which keep a browser per tile for
// hours) take `-svc-` tickets by running with PEACH_CHROMIUM_CLASS=service. at
// most two thirds of the limit can be held by services, and a service waiting
// beyond that cap is invisible to builds, so a board can never take more than
// its share and short builds always keep the remaining third plus anything
// the boards leave idle.
//
// self-contained on purpose: packages/peach-engine/src/playwright-sim-host.ts
// inlines both functions into its CJS source with toString(), so they take node
// modules and each other as arguments and close over nothing.

export type ChromiumQueueDeps = {
  fs: typeof import('node:fs')
  os: typeof import('node:os')
  path: typeof import('node:path')
  childProcess: typeof import('node:child_process')
}

export type ChromiumAdmissionDeps = ChromiumQueueDeps & {
  // the label printed while waiting, so a stalled caller says why
  label: string
  // readChromiumQueue, passed in because an inlined copy cannot name it
  readQueue: typeof readChromiumQueue
  signal?: AbortSignal
}

export type ChromiumQueue = {
  dir: string
  limit: number
  // admissible tickets in creation order: the first `limit` hold slots, the
  // rest wait. services beyond their cap are in `capped`, not here
  tickets: string[]
  capped: string[]
}

// a replay that reserves builder cores reserves this many per Linux browser
// it opens, the rate readChromiumQueue admits them at.
export const LINUX_CORES_PER_BROWSER = 6

// reads the machine's queue, pruning tickets whose process died. `verified`
// caches each ticket's pid start-time match across reads, and `own` is never
// pruned.
export function readChromiumQueue(
  deps: ChromiumQueueDeps,
  verified: Map<string, boolean>,
  own?: string,
): ChromiumQueue {
  const { fs, os, path, childProcess } = deps
  // a session TMPDIR is per agent, so the queue lives at the machine's /tmp
  const dir = path.join(
    process.platform === 'win32' ? os.tmpdir() : '/tmp',
    'chromium-admission',
  )
  fs.mkdirSync(dir, { recursive: true })
  // one GPU chrome per two cores on hardware-GPU hosts, and one per six cores
  // on Linux where software SwiftShader holds multiple CPU threads per browser
  // (~5-6 cores for a busy sim). the queue is machine-wide, so every caller
  // ranks against the machine's cores: a caller pinned to a few cpus must not
  // read a smaller limit than the rest
  const coresPerBrowser = process.platform === 'linux' ? LINUX_CORES_PER_BROWSER : 2
  const limit = Math.max(2, Math.floor(os.cpus().length / coresPerBrowser))

  // a pid alone can be reused, and a reused pid belongs to a process that
  // started after the holder died. so a ticket is stale only when its pid
  // started after the start second the ticket recorded, read once per ticket
  // with one ps for every unread ticket. the recorded start comes from
  // process.uptime(), which only ever trails the real start (startup latency,
  // an exec after a fork, a sleep), so a live holder's pid never starts after
  // it. a ps that fails or prints nothing usable proves nothing, and kill()
  // already proved the pid alive, so the ticket stays and a dead pid is pruned
  // by the next read's kill()
  const alive = (pid: number): boolean => {
    try {
      process.kill(pid, 0)
      return true
    } catch (err) {
      // EPERM: alive, owned by another user
      return err instanceof Error && 'code' in err && err.code === 'EPERM'
    }
  }
  const entries = fs.readdirSync(dir).map((entry) => {
    const match = /^(\d+)-(\d+)-/.exec(entry)
    const pid = match ? Number(match[1]) : 0
    const held = entry === own || (match !== null && alive(pid))
    return { entry, pid, start: match ? Number(match[2]) : 0, held }
  })
  // an admission scan can count reused pids as live until there is contention:
  // a conservative count below the limit already proves the launch fits.
  const heldEntries = entries.filter((e) => e.held)
  const unread =
    !own || heldEntries.length > limit
      ? heldEntries.filter(
          (e) => e.entry !== own && e.pid !== process.pid && !verified.has(e.entry),
        )
      : []
  if (unread.length) {
    const startedAt = new Map<number, number>()
    const out = childProcess.spawnSync(
      'ps',
      ['-p', unread.map((e) => e.pid).join(','), '-o', 'pid=,lstart='],
      { encoding: 'utf8' },
    ).stdout
    for (const line of (out ?? '').split('\n')) {
      const m = /^\s*(\d+)\s+(.+?)\s*$/.exec(line)
      if (m) startedAt.set(Number(m[1]), Date.parse(m[2]!))
    }
    for (const e of unread) {
      const at = startedAt.get(e.pid)
      if (at === undefined || Number.isNaN(at)) continue
      verified.set(e.entry, at / 1000 <= e.start + 2)
    }
  }

  const tickets: { entry: string; created: bigint }[] = []
  for (const { entry, held } of entries) {
    if (!held || verified.get(entry) === false) {
      try {
        fs.unlinkSync(path.join(dir, entry))
      } catch {}
      continue
    }
    try {
      // tickets are never written after creation, so ctime is creation time
      tickets.push({
        entry,
        created: fs.statSync(path.join(dir, entry), { bigint: true }).ctimeNs,
      })
    } catch {}
  }
  tickets.sort((a, b) =>
    a.created === b.created
      ? a.entry < b.entry
        ? -1
        : 1
      : a.created < b.created
        ? -1
        : 1,
  )
  // services past the cap queue among themselves and take no part in ranking
  const serviceLimit = Math.floor((limit * 2) / 3)
  const capped: string[] = []
  let services = 0
  const admissible = tickets.filter(({ entry }) => {
    if (!/^\d+-\d+-svc-/.test(entry) || ++services <= serviceLimit) return true
    capped.push(entry)
    return false
  })
  return { dir, limit, tickets: admissible.map((t) => t.entry), capped }
}

export async function acquireChromiumAdmission(
  deps: ChromiumAdmissionDeps,
): Promise<() => void> {
  const { fs, path, label, readQueue, signal } = deps
  signal?.throwIfAborted()
  const queuedAt = Date.now()
  const verified = new Map<string, boolean>()
  const startedAt = Math.round(Date.now() / 1000 - process.uptime())
  const service = process.env.PEACH_CHROMIUM_CLASS === 'service'
  const name = `${process.pid}-${startedAt}-${service ? 'svc-' : ''}${Math.random().toString(36).slice(2, 10)}`
  const ticket = path.join(readQueue(deps, verified, name).dir, name)
  fs.closeSync(fs.openSync(ticket, 'wx'))
  let released = false
  const release = () => {
    if (released) return
    released = true
    process.removeListener('exit', release)
    try {
      fs.unlinkSync(ticket)
    } catch {}
  }
  process.on('exit', release)
  signal?.addEventListener('abort', release, { once: true })

  let waited = false
  try {
    while (true) {
      signal?.throwIfAborted()
      const { limit, tickets, capped } = readQueue(deps, verified, name)
      const rank = tickets.indexOf(name)
      if (rank < 0 && !capped.includes(name)) {
        throw new Error(`[chromium-admission] ${label}: reservation disappeared`)
      }
      if (rank >= 0 && rank < limit) {
        if (waited) {
          process.stderr.write(
            `Browser slot free after ${Math.round((Date.now() - queuedAt) / 1000)}s, continuing\n`,
          )
        }
        return release
      }
      if (!waited) {
        process.stderr.write(
          `Waiting for a browser slot: ${limit} browser launches already run on this machine, queued ${rank < 0 ? 'behind the service cap' : rank - limit + 1}\n`,
        )
        waited = true
      }
      await new Promise<void>((resolve, reject) => {
        const abort = () => {
          clearTimeout(timer)
          signal?.removeEventListener('abort', abort)
          reject(
            new Error(`[chromium-admission] ${label}: cancelled`, {
              cause: signal?.reason,
            }),
          )
        }
        const timer = setTimeout(() => {
          signal?.removeEventListener('abort', abort)
          resolve()
        }, 500)
        signal?.addEventListener('abort', abort, { once: true })
        if (signal?.aborted) abort()
      })
    }
  } catch (error) {
    release()
    throw error
  } finally {
    signal?.removeEventListener('abort', release)
  }
}

// host-wide admission for our own playwright chromium launches. every reaped
// launcher on a machine (agents' probes, captures, tests) shares one queue,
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
// ever leave from ahead of a waiter, never cut in front of it. peach simulator
// hosts take no ticket: how many simulators to run is the user's call.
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
  // tickets in creation order: the first `limit` hold slots, the rest wait
  tickets: string[]
}

// replay launchers reserve this many builder cores per Linux browser so
// heavy app replays never outrun the machine-wide browser queue below.
export const LINUX_CORES_PER_BROWSER = 6
// a recorded Telegram replay averages 2.8 cores on Apple silicon, where the GPU draws.
export const REPLAY_CORES_PER_BROWSER =
  process.platform === 'darwin' ? 3 : LINUX_CORES_PER_BROWSER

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
  // every account on the machine queues here, so its owner opens it to all as /tmp is
  if (fs.statSync(dir).uid === process.getuid?.()) fs.chmodSync(dir, 0o1777)
  // one GPU chrome per two cores on hardware-GPU hosts. on Linux software
  // SwiftShader hosts, bound the shared host queue by both CPU (3 cores/browser)
  // and the shared slice or cgroup root memory ceiling (5 GiB/browser — live
  // beast/beast2 PSS peaks at ~1.3-2.5 GiB — skipping per-job *.scope and
  // per-runner *.service limits so every caller in the FIFO ranks against one
  // common cap): ~42 slots on beast2 (cpu-bound at 128/3) and ~16 on beast
  // (81 GiB runners.slice; 10-11 under gate/remotebuild slices).
  let limit: number
  if (process.platform === 'linux') {
    const cpuCap = Math.floor(os.cpus().length / 3)
    let memBytes = os.totalmem()
    if (fs.existsSync('/proc/self/cgroup')) {
      try {
        const cgroup = fs.readFileSync('/proc/self/cgroup', 'utf8')
        const match = /^0::(\/.*)$/m.exec(cgroup)
        if (match?.[1]) {
          let rel = match[1]
          while (true) {
            if (rel === '/' || path.basename(rel).endsWith('.slice')) {
              const cgroupDir =
                rel === '/' ? '/sys/fs/cgroup' : path.join('/sys/fs/cgroup', rel)
              for (const file of ['memory.high', 'memory.max']) {
                const limitPath = path.join(cgroupDir, file)
                if (!fs.existsSync(limitPath)) continue
                const bytes = Number(fs.readFileSync(limitPath, 'utf8').trim())
                if (Number.isFinite(bytes) && bytes > 0 && bytes < memBytes)
                  memBytes = bytes
              }
            }
            if (rel === '/' || rel === '.') break
            rel = path.dirname(rel)
          }
        }
      } catch {
        memBytes = os.totalmem()
      }
    }
    const memCap = Math.floor(memBytes / (5 * 1024 ** 3))
    limit = Math.max(2, Math.min(cpuCap, memCap))
  } else {
    limit = Math.max(2, Math.floor(os.cpus().length / 2))
  }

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
      // EPERM: alive, owned by another user. inside jest the error is of another realm
      return Reflect.get(Object(err), 'code') === 'EPERM'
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
    // the query process-table.ts windowsProcessLines runs, written out because an inlined copy
    // of this function cannot import it
    const windowsFilter = unread.map((e) => `ProcessId=${e.pid}`).join(' OR ')
    const windowsStart =
      "[string]$_.ProcessId + ' ' + $_.CreationDate.ToUniversalTime().ToString('o')"
    const out = (
      process.platform === 'win32'
        ? // runner-toolchain-platform: win32
          childProcess.spawnSync(
            'powershell.exe',
            [
              '-NoProfile',
              '-NonInteractive',
              '-Command',
              `Get-CimInstance Win32_Process -Filter '${windowsFilter}' | ForEach-Object { ${windowsStart} }`,
            ],
            { encoding: 'utf8', windowsHide: true },
          )
        : childProcess.spawnSync(
            'ps',
            ['-p', unread.map((e) => e.pid).join(','), '-o', 'pid=,lstart='],
            { encoding: 'utf8', windowsHide: true },
          )
    ).stdout
    for (const line of (out ?? '').split(/\r?\n/)) {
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
  return { dir, limit, tickets: tickets.map((t) => t.entry) }
}

export async function acquireChromiumAdmission(
  deps: ChromiumAdmissionDeps,
): Promise<() => void> {
  const { fs, path, label, readQueue, signal } = deps
  signal?.throwIfAborted()
  const queuedAt = Date.now()
  const verified = new Map<string, boolean>()
  const startedAt = Math.round(Date.now() / 1000 - process.uptime())
  const name = `${process.pid}-${startedAt}-${Math.random().toString(36).slice(2, 10)}`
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
      const { limit, tickets } = readQueue(deps, verified, name)
      const rank = tickets.indexOf(name)
      if (rank < 0) {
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

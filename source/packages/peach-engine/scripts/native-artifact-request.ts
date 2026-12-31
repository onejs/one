import { randomUUID } from 'node:crypto'
import os from 'node:os'
import { setTimeout as sleep } from 'node:timers/promises'
import {
  ITERATION_QUEUE_BUDGET_MS,
  reportIterationTiming,
} from '../../../scripts/lib/iteration-timing.ts'
import {
  builderR2ReadOnly,
  loadBuilderR2Credentials,
  readR2ObjectWithMetadata,
  R2PreconditionFailed,
  uploadToR2,
} from './s3.ts'

const PREEMPT_WINDOW_MS = 60_000

interface R2Lease {
  schema: 'r2-single-flight-v1'
  id: string
  host: string
  pid: number
  label: string
  startedAtMs: number
  heartbeatAtMs: number
  ttlMs: number
  priority?: number
  // the producer's build failed; requesters that waited on it share the error
  failure?: string
}

// kept dependency-free because self-contained remote build scripts import builder-archive without node_modules
function parseR2Lease(body: unknown): R2Lease {
  if (typeof body !== 'object' || body === null)
    throw new Error('invalid R2 lease: expected object')
  const nonEmpty = (key: string): string => {
    const value: unknown = Reflect.get(body, key)
    if (typeof value !== 'string' || value.length === 0)
      throw new Error(`invalid R2 lease: expected non-empty string for ${key}`)
    return value
  }
  const positiveInt = (key: string): number => {
    const value: unknown = Reflect.get(body, key)
    if (typeof value !== 'number' || !Number.isInteger(value) || value <= 0)
      throw new Error(`invalid R2 lease: expected positive integer for ${key}`)
    return value
  }
  const schema: unknown = Reflect.get(body, 'schema')
  if (schema !== 'r2-single-flight-v1')
    throw new Error(`invalid R2 lease schema: ${String(schema)}`)
  const rawPriority: unknown = Reflect.get(body, 'priority')
  if (
    rawPriority !== undefined &&
    (typeof rawPriority !== 'number' || !Number.isInteger(rawPriority))
  )
    throw new Error('invalid R2 lease: expected integer for priority')
  const failure: unknown = Reflect.get(body, 'failure')
  if (failure !== undefined && typeof failure !== 'string')
    throw new Error('invalid R2 lease: expected string for failure')
  return {
    schema: 'r2-single-flight-v1',
    id: nonEmpty('id'),
    host: nonEmpty('host'),
    pid: positiveInt('pid'),
    label: nonEmpty('label'),
    startedAtMs: positiveInt('startedAtMs'),
    heartbeatAtMs: positiveInt('heartbeatAtMs'),
    ttlMs: positiveInt('ttlMs'),
    ...(rawPriority !== undefined ? { priority: rawPriority } : {}),
    ...(failure !== undefined ? { failure } : {}),
  }
}

function isLocalOwnerDead(owner: R2Lease): boolean {
  if (owner.host !== os.hostname()) return false
  try {
    process.kill(owner.pid, 0)
    return false
  } catch (error) {
    return error instanceof Error && 'code' in error && error.code === 'ESRCH'
  }
}

// a lease names a live producer until its heartbeat ages past its ttl.
export async function r2LeaseHeld(
  leaseKey: string,
  bucket = 'soot-cf-demo-files',
): Promise<boolean> {
  loadBuilderR2Credentials()
  const object = await readR2ObjectWithMetadata(leaseKey, 10_000, bucket)
  if (!object) return false
  const body: unknown = JSON.parse(object.bytes.toString('utf8'))
  if (body === null) return false
  const owner = parseR2Lease(body)
  return (
    owner.failure === undefined &&
    Date.now() - owner.heartbeatAtMs <= owner.ttlMs &&
    !isLocalOwnerDead(owner)
  )
}

export async function withR2SingleFlight<T>({
  bucket = 'soot-cf-demo-files',
  leaseKey,
  label,
  ttlMs = 5 * 60_000,
  heartbeatMs = Math.min(90_000, Math.max(1_000, Math.floor(ttlMs / 3))),
  pollMs = 5_000,
  timeoutMs = 45 * 60_000,
  waitOnly = false,
  priority,
  onBusy,
  onRemoteWait,
  checkReady,
  build,
  signal,
  requestedAtMs = Date.now(),
}: {
  bucket?: string
  leaseKey: string
  label: string
  ttlMs?: number
  heartbeatMs?: number
  pollMs?: number
  timeoutMs?: number
  waitOnly?: boolean
  priority?: number
  onBusy?: () => T
  onRemoteWait?: () => void
  checkReady: () => Promise<T | undefined>
  build: (signal: AbortSignal) => Promise<T>
  signal?: AbortSignal
  // a request made before a producer recorded its failure shares that failure
  requestedAtMs?: number
}): Promise<T> {
  signal?.throwIfAborted()
  if (builderR2ReadOnly()) {
    const hit = await checkReady()
    return hit !== undefined ? hit : build(signal ?? new AbortController().signal)
  }

  const readLease = async () => {
    const object = await readR2ObjectWithMetadata(leaseKey, 10_000, bucket)
    if (!object) return { etag: null, owner: undefined }
    if (!object.etag) throw new Error(`R2 lease lacks an ETag: ${leaseKey}`)
    const body: unknown = JSON.parse(object.bytes.toString('utf8'))
    return {
      etag: object.etag,
      owner: body === null ? undefined : parseR2Lease(body),
    }
  }

  const replaceLease = async (
    lease: R2Lease | null,
    etag: string | null,
  ): Promise<{ ok: true; etag: string | null } | { ok: false; etag: null }> => {
    try {
      let nextEtag: string | null = null
      // a lease write is tiny: a stalled attempt must fail and retry well inside
      // the ttl, or one hung heartbeat holds the next ones until the lease expires
      await uploadToR2(
        leaseKey,
        Buffer.from(JSON.stringify(lease)),
        'application/json',
        'no-store',
        etag === null ? true : { etag },
        bucket,
        undefined,
        10_000,
        undefined,
        (value) => {
          nextEtag = value
        },
      )
      return { ok: true, etag: nextEtag }
    } catch (error) {
      if (!(error instanceof R2PreconditionFailed)) throw error
      return { ok: false, etag: null }
    }
  }

  const deadline = Date.now() + timeoutMs
  let lastLoggedAt = 0
  let lastOwner = 'unknown'
  let queuedAt: number | undefined
  let warned = false
  const step = `${label} shared artifact`
  const effectivePriority = waitOnly ? priority : (priority ?? 0)
  const leaveQueue = (exit: number) => {
    if (queuedAt === undefined) return
    const queueMs = performance.now() - queuedAt
    reportIterationTiming(step, queueMs, { queueMs, exit, summary: true })
    queuedAt = undefined
  }
  using queue = {
    [Symbol.dispose]() {
      leaveQueue(1)
    },
  }

  while (Date.now() < deadline) {
    signal?.throwIfAborted()
    const hit = await checkReady()
    if (hit !== undefined) {
      leaveQueue(0)
      return hit
    }
    const { etag, owner: current } = await readLease()
    if (current?.failure !== undefined && current.heartbeatAtMs > requestedAtMs)
      throw new Error(
        `${label} failed on its producer ${current.host}:${current.pid}: ${current.failure}`,
      )
    const owner = current?.failure === undefined ? current : undefined
    const now = Date.now()
    const ownerPriority = owner?.priority ?? 0
    // a takeover starts the build over, so it only pays before the owner has done much
    const canPreempt =
      owner !== undefined &&
      now - owner.startedAtMs < PREEMPT_WINDOW_MS &&
      effectivePriority !== undefined &&
      effectivePriority > ownerPriority
    if (
      !owner ||
      now - owner.heartbeatAtMs > owner.ttlMs ||
      isLocalOwnerDead(owner) ||
      canPreempt
    ) {
      if (waitOnly) {
        leaveQueue(0)
        return await build(signal ?? new AbortController().signal)
      }
      const lease: R2Lease = {
        schema: 'r2-single-flight-v1',
        id: randomUUID(),
        host: os.hostname(),
        pid: process.pid,
        label,
        startedAtMs: now,
        heartbeatAtMs: now,
        ttlMs,
        ...(effectivePriority ? { priority: effectivePriority } : {}),
      }
      const acquired = await replaceLease(lease, etag)
      if (!acquired.ok) continue
      let ownedEtag: string | null = acquired.etag
      leaveQueue(0)
      if (canPreempt && owner) {
        const age = Math.max(0, Math.round((now - owner.startedAtMs) / 1000))
        console.error(
          `[shared-cache] preempting ${label} producer ${owner.host}:${owner.pid} (priority ${ownerPriority} -> ${effectivePriority}, running ${age}s)`,
        )
      }

      let preemptedBy: R2Lease | undefined
      let failure: string | undefined
      const updateOwnedLease = async (action: 'renew' | 'release') => {
        const nextLease = () =>
          action === 'renew'
            ? { ...lease, heartbeatAtMs: Date.now() }
            : failure === undefined
              ? null
              : { ...lease, heartbeatAtMs: Date.now(), failure }
        // fast path: conditional PUT against the last ETag we wrote skips a serial GET;
        // any concurrent takeover returns 412 and falls through to readLease().
        if (ownedEtag !== null) {
          const next = nextLease()
          const direct = await replaceLease(next, ownedEtag)
          if (direct.ok) {
            ownedEtag = direct.etag
            return next?.heartbeatAtMs
          }
          ownedEtag = null
        }
        for (let attempt = 0; attempt < 2; attempt++) {
          const current = await readLease()
          if (current.owner?.id !== lease.id) {
            if (current.owner) preemptedBy = current.owner
            return
          }
          // reading the owner can take several heartbeat intervals under build load.
          const next = nextLease()
          const replaced = await replaceLease(next, current.etag)
          if (replaced.ok) {
            ownedEtag = replaced.etag
            return next?.heartbeatAtMs
          }
          const latest = await readLease()
          if (latest.owner?.id !== lease.id) {
            if (latest.owner) preemptedBy = latest.owner
            return
          }
        }
      }
      const controller = new AbortController()
      const buildSignal = signal
        ? AbortSignal.any([signal, controller.signal])
        : controller.signal
      const lostLease = () =>
        controller.abort(
          new Error(
            preemptedBy
              ? `yielded the R2 lease for ${label} to ${preemptedBy.host}:${preemptedBy.pid}`
              : `lost the R2 lease for ${label} during its build`,
          ),
        )
      // stop the compiler before another requester can take an expired claim,
      // checking R2 once at expiry so a stalled event loop renews an uncontested
      // lease or discovers a new owner to wait on.
      let expires: ReturnType<typeof setTimeout>
      let heartbeatPending: Promise<void> | undefined
      const armHardExpiry = (ms: number) => {
        clearTimeout(expires)
        expires = setTimeout(lostLease, Math.max(0, ms))
      }
      const renew = (onExpired: boolean) => {
        if (controller.signal.aborted) return
        if (heartbeatPending) {
          if (onExpired) armHardExpiry(heartbeatMs)
          return
        }
        if (onExpired) armHardExpiry(heartbeatMs)
        heartbeatPending = updateOwnedLease('renew')
          .then((heartbeatAtMs) => {
            if (controller.signal.aborted) return
            if (heartbeatAtMs !== undefined) {
              clearTimeout(expires)
              expires = expiry(heartbeatAtMs)
            } else lostLease()
          })
          .catch((error: unknown) => {
            const message = error instanceof Error ? error.message : String(error)
            console.error(`[shared-cache] lease heartbeat warning (${label}): ${message}`)
            if (onExpired) lostLease()
          })
          .finally(() => {
            heartbeatPending = undefined
          })
      }
      const expiry = (heartbeatAtMs: number) =>
        setTimeout(
          () => renew(true),
          Math.max(0, heartbeatAtMs + ttlMs - heartbeatMs - Date.now()),
        )
      expires = expiry(now)
      const timer = setInterval(() => renew(false), heartbeatMs)
      try {
        const hitBeforeBuild = await checkReady()
        if (hitBeforeBuild !== undefined) return hitBeforeBuild
        buildSignal.throwIfAborted()
        console.error(`[shared-cache] producing ${label}`)
        let result: T
        try {
          result = await build(buildSignal)
        } catch (error: unknown) {
          signal?.throwIfAborted()
          // report delivery can fail after a producer has published the artifact.
          const published = await checkReady()
          if (published !== undefined) return published
          if (preemptedBy && !signal?.aborted) {
            console.error(
              `[shared-cache] ${label} yielded to ${preemptedBy.host}:${preemptedBy.pid}; waiting for its upload`,
            )
            continue
          }
          // a compiler prints its progress first, so its error lines lead what is kept.
          const [first, ...output] = (
            error instanceof Error ? error.message : String(error)
          ).split('\n')
          const errors = output.filter((line) => /\berror: /i.test(line))
          failure = [first, ...new Set(errors), ...output].join('\n').slice(0, 2000)
          throw error
        }
        if (controller.signal.aborted) {
          const published = await checkReady()
          if (published !== undefined) return published
          if (preemptedBy && !signal?.aborted) {
            console.error(
              `[shared-cache] ${label} yielded to ${preemptedBy.host}:${preemptedBy.pid}; waiting for its upload`,
            )
            continue
          }
          controller.signal.throwIfAborted()
        }
        return result
      } finally {
        clearInterval(timer)
        await heartbeatPending
        clearTimeout(expires)
        if (!preemptedBy) {
          await updateOwnedLease('release').catch((error: unknown) => {
            const message = error instanceof Error ? error.message : String(error)
            console.error(`[shared-cache] lease release warning (${label}): ${message}`)
          })
        }
      }
    }

    if (onBusy) return onBusy()
    if (queuedAt === undefined && owner.host !== os.hostname()) onRemoteWait?.()
    queuedAt ??= performance.now()
    const queueMs = performance.now() - queuedAt
    if (!warned && queueMs > ITERATION_QUEUE_BUDGET_MS) {
      reportIterationTiming(step, queueMs, { queueMs })
      warned = true
    }
    lastOwner = `${owner.host}:${owner.pid}`
    if (Date.now() - lastLoggedAt >= 60_000) {
      const age = Math.max(0, Math.round((Date.now() - owner.startedAtMs) / 1000))
      console.error(
        `[shared-cache] ${label} awaits its producer (${Math.round(queueMs / 1000)}s queued, building on ${owner.host}, pid ${owner.pid}, running ${age}s)`,
      )
      lastLoggedAt = Date.now()
    }
    await sleep(Math.min(pollMs, Math.max(100, deadline - Date.now())), undefined, {
      signal,
    })
  }

  throw new Error(
    `timed out waiting ${(timeoutMs / 60_000).toFixed(0)}m for ${label} (lease ${leaseKey}, last owner ${lastOwner})`,
  )
}

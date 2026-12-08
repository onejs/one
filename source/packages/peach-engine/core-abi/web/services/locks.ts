// cold-path Web Locks API (navigator.locks) for the Duo Bun AOT host.
type LockMode = 'exclusive' | 'shared'

interface LockInfo {
  name: string
  mode: LockMode
}

interface LockOptions {
  mode?: LockMode
  ifAvailable?: boolean
  steal?: boolean
  signal?: AbortSignal
}

interface PendingRequest {
  name: string
  mode: LockMode
  grant: () => void
  reject: (reason: unknown) => void
  signal?: AbortSignal
  onAbort?: () => void
}

interface HeldLock {
  name: string
  mode: LockMode
  release: () => void
}

class DuoLockManager {
  private held = new Map<string, HeldLock[]>()
  private pending: PendingRequest[] = []

  private canGrant(name: string, mode: LockMode): boolean {
    const active = this.held.get(name)
    if (!active || active.length === 0) return true
    return mode === 'shared' && active.every((lock) => lock.mode === 'shared')
  }

  private pump(): void {
    for (let i = 0; i < this.pending.length; ) {
      const req = this.pending[i]!
      if (this.canGrant(req.name, req.mode)) {
        this.pending.splice(i, 1)
        if (req.signal && req.onAbort) {
          req.signal.removeEventListener('abort', req.onAbort)
        }
        req.grant()
      } else {
        i++
      }
    }
  }

  async request<T>(
    name: string,
    optionsOrCallback: LockOptions | ((lock: LockInfo | null) => T | Promise<T>),
    maybeCallback?: (lock: LockInfo | null) => T | Promise<T>,
  ): Promise<T> {
    const options: LockOptions =
      typeof optionsOrCallback === 'function' ? {} : optionsOrCallback
    const callback =
      typeof optionsOrCallback === 'function' ? optionsOrCallback : maybeCallback
    if (typeof callback !== 'function') throw new TypeError('Lock callback is required')

    const mode: LockMode = options.mode ?? 'exclusive'
    if (options.signal?.aborted) {
      throw options.signal.reason ?? new Error('Lock request aborted')
    }

    if (options.steal) {
      this.held.delete(name)
    } else if (options.ifAvailable && !this.canGrant(name, mode)) {
      return await callback(null)
    }

    if (!this.canGrant(name, mode)) {
      await new Promise<void>((resolve, reject) => {
        const entry: PendingRequest = {
          name,
          mode,
          grant: resolve,
          reject,
          signal: options.signal,
        }
        if (options.signal) {
          entry.onAbort = () => {
            const idx = this.pending.indexOf(entry)
            if (idx >= 0) this.pending.splice(idx, 1)
            reject(options.signal?.reason ?? new Error('Lock request aborted'))
          }
          options.signal.addEventListener('abort', entry.onAbort, { once: true })
        }
        this.pending.push(entry)
      })
    }

    const active = this.held.get(name) ?? []
    let released = false
    const lockRecord: HeldLock = {
      name,
      mode,
      release: () => {
        if (released) return
        released = true
        const list = this.held.get(name)
        if (list) {
          const idx = list.indexOf(lockRecord)
          if (idx >= 0) list.splice(idx, 1)
          if (list.length === 0) this.held.delete(name)
        }
        this.pump()
      },
    }
    active.push(lockRecord)
    this.held.set(name, active)

    try {
      return await callback({ name, mode })
    } finally {
      lockRecord.release()
    }
  }

  async query(): Promise<{ held: LockInfo[]; pending: LockInfo[] }> {
    const held: LockInfo[] = []
    for (const list of this.held.values()) {
      for (const item of list) held.push({ name: item.name, mode: item.mode })
    }
    const pending: LockInfo[] = this.pending.map((item) => ({
      name: item.name,
      mode: item.mode,
    }))
    return { held, pending }
  }
}

export function installLocksService(): void {
  const nav: object =
    typeof globalThis.navigator === 'object' && globalThis.navigator !== null
      ? globalThis.navigator
      : {}
  if (!('navigator' in globalThis)) {
    Object.defineProperty(globalThis, 'navigator', {
      value: nav,
      configurable: true,
      writable: true,
    })
  }
  if (!('locks' in nav)) {
    Object.defineProperty(nav, 'locks', {
      value: new DuoLockManager(),
      configurable: true,
      writable: true,
    })
  }
}

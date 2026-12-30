import { spawn, spawnSync } from 'node:child_process'
import { closeSync, constants, mkdirSync, openSync } from 'node:fs'
import { dirname } from 'node:path'
import { terminateProcessGroup } from '../../packages/one-native-engine/src/process-group.ts'

// flock follows the open file description on macOS and Linux. perl locks
// a duplicate on stdin and exits. only the owner closing its descriptor
// releases the lock. never unlink a lock file while another opener may exist.
// native flock(2) operations on macOS and Linux are LOCK_SH, LOCK_EX and LOCK_EX | LOCK_NB.
const operation = { shared: '1', wait: '2', try: '6' }
const LOCK_PERL = `flock(STDIN, $ARGV[0]) or do {
  exit 75 if $!{EWOULDBLOCK};
  die "flock: $!";
}`

function openLock(file: string, existing?: 'directory') {
  if (!existing) mkdirSync(dirname(file), { recursive: true })
  const fd = openSync(file, existing ? constants.O_DIRECTORY | constants.O_NOFOLLOW : 'a')
  let open = true
  return {
    fd,
    release: () => {
      if (!open) return
      open = false
      closeSync(fd)
    },
  }
}

function acquired(
  file: string,
  mode: keyof typeof operation,
  code: number | null,
  error: string,
) {
  if (code === 0) return true
  if (mode === 'try' && code === 75) return false
  throw new Error(`lock ${file} exited ${code ?? 'unknown'}: ${error.trim()}`)
}

async function acquire(
  file: string,
  mode: 'wait' | 'try' | 'shared',
  startTimeoutMs?: number,
) {
  const lock = openLock(file)
  let held = false
  try {
    const child = spawn('perl', ['-e', LOCK_PERL, operation[mode]], {
      stdio: [lock.fd, 'ignore', 'pipe'],
    })
    let stderr = ''
    child.stderr?.on('data', (chunk: Buffer) => (stderr += chunk.toString()))
    const code = await new Promise<number | null>((resolve, reject) => {
      // a late close must not settle a timed-out call ahead of tree teardown.
      let stopping = false
      const timer =
        startTimeoutMs === undefined
          ? undefined
          : setTimeout(() => {
              stopping = true
              const message = `lock ${file} did not start${stderr ? `: ${stderr.trim()}` : ''}`
              terminateProcessGroup(child, 'SIGKILL').then(
                () => reject(new Error(message)),
                (error: unknown) =>
                  reject(
                    new Error(
                      `${message}\nprocess tree teardown failed: ${String(error)}`,
                    ),
                  ),
              )
            }, startTimeoutMs)
      child.once('error', (error) => {
        clearTimeout(timer)
        if (stopping) return
        reject(error)
      })
      child.once('close', (code) => {
        clearTimeout(timer)
        if (stopping) return
        resolve(code)
      })
    })
    held = acquired(file, mode, code, stderr || child.signalCode || '')
    return { held, release: async () => lock.release() }
  } finally {
    if (!held) lock.release()
  }
}

async function withWaitingLock<T>(
  file: string,
  fn: () => T | Promise<T>,
  mode: 'wait' | 'shared',
  startTimeoutMs?: number,
): Promise<T> {
  const lock = await acquire(file, mode, startTimeoutMs)
  try {
    return await fn()
  } finally {
    await lock.release()
  }
}

/** runs `fn` holding the exclusive lock on `file`. */
export function withKernelLock<T>(
  file: string,
  fn: () => T | Promise<T>,
  startTimeoutMs?: number,
): Promise<T> {
  return withWaitingLock(file, fn, 'wait', startTimeoutMs)
}

/** holds the exclusive lock on `file` until the returned release runs. */
export async function holdKernelLock(file: string): Promise<() => Promise<void>> {
  return (await acquire(file, 'wait')).release
}

/** holds a shared lock on `file` alongside other readers until the returned release runs. */
export async function holdSharedKernelLock(file: string): Promise<() => Promise<void>> {
  return (await acquire(file, 'shared')).release
}

/** runs `fn` alongside other readers while keeping exclusive writers out. */
export function withSharedKernelLock<T>(
  file: string,
  fn: () => T | Promise<T>,
): Promise<T> {
  return withWaitingLock(file, fn, 'shared')
}

/** runs `fn` holding the lock on `file`, or returns null at once when another process holds it. */
export async function tryWithKernelLock<T>(
  file: string,
  fn: () => T | Promise<T>,
): Promise<{ value: T } | null> {
  const lock = await acquire(file, 'try')
  if (!lock.held) return null
  try {
    return { value: await fn() }
  } finally {
    await lock.release()
  }
}

export function holdKernelLockSync(file: string, timeoutMs: number): () => void {
  const release = holdKernelLockSyncMode(file, timeoutMs, 'wait')
  if (!release) throw new Error(`lock ${file} was not acquired`)
  return release
}

// a busy lock answers at once; the bound only covers starting the helper.
export function tryHoldKernelLockSync(
  file: string,
  existing?: 'directory',
): (() => void) | undefined {
  return holdKernelLockSyncMode(file, 10_000, 'try', existing)
}

function holdKernelLockSyncMode(
  file: string,
  timeoutMs: number,
  mode: 'wait' | 'try',
  existing?: 'directory',
): (() => void) | undefined {
  const lock = openLock(file, existing)
  let held = false
  try {
    const result = spawnSync('perl', ['-e', LOCK_PERL, operation[mode]], {
      stdio: [lock.fd, 'ignore', 'pipe'],
      encoding: 'utf8',
      timeout: Math.max(1, timeoutMs),
      killSignal: 'SIGKILL',
    })
    if (result.error && 'code' in result.error && result.error.code === 'ETIMEDOUT') {
      throw new Error(`lock ${file} not acquired within ${timeoutMs}ms`, {
        cause: result.error,
      })
    }
    if (result.error) throw result.error
    held = acquired(file, mode, result.status, result.stderr || result.signal || '')
    return held ? lock.release : undefined
  } finally {
    if (!held) lock.release()
  }
}

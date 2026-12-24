import { spawn } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import { closeSync, mkdirSync, openSync, readSync, rmSync } from 'node:fs'
import { dirname } from 'node:path'
import { terminateProcessTree } from '../../packages/one-native-engine/src/process-group.ts'

type LockMode = 'wait' | 'try' | 'shared'

// a kernel lock on a persistent file, held by a child until this side closes its
// stdin. the kernel drops it when the holder dies, so no pid, staleness or unlink
// protocol exists; never unlink the file, because a waiter holding the old inode
// would then share the lock with a new one.
const LOCK_PERL = `
use Fcntl qw(LOCK_EX LOCK_NB LOCK_SH);
my ($file, $mode) = @ARGV;
open my $fh, '>>', $file or die $!;
if ($mode eq 'try') {
  flock($fh, LOCK_EX | LOCK_NB) or do { print "busy\\n"; exit 0 };
} else {
  flock($fh, ($mode eq 'shared' ? LOCK_SH : LOCK_EX)) or die $!;
}
$| = 1;
print "ready\\n";
sysread STDIN, my $buf, 1;
`

// Windows has neither flock nor perl: a handle that shares the file with no other
// holder is its exclusive lock, and one that shares reading and writing its shared
// lock. a sharing (32) or lock (33) violation means another holder has it.
const LOCK_POWERSHELL = `
$ErrorActionPreference = 'Stop'
$file = $env:ONE_KERNEL_LOCK_FILE
$mode = $env:ONE_KERNEL_LOCK_MODE
$share = if ($mode -eq 'shared') { 'ReadWrite' } else { 'None' }
while ($true) {
  try {
    $lock = [IO.File]::Open($file, 'OpenOrCreate', 'ReadWrite', $share)
    break
  } catch {
    $cause = $_.Exception.GetBaseException()
    if (-not ($cause -is [IO.IOException]) -or ($cause.HResult -band 0xFFFF) -notin 32, 33) {
      throw
    }
    if ($mode -eq 'try') { [Console]::Out.Write("busy\`n"); exit 0 }
    Start-Sleep -Milliseconds 50
  }
}
[Console]::Out.Write("ready\`n")
[void][Console]::In.Read()
`

// the program that holds a lock on this host, with what it reads the lock from
export function lockHolder(file: string, mode: LockMode, platform: NodeJS.Platform) {
  return platform === 'win32'
    ? {
        command: 'powershell.exe',
        args: [
          '-NoLogo',
          '-NoProfile',
          '-NonInteractive',
          '-EncodedCommand',
          Buffer.from(LOCK_POWERSHELL, 'utf16le').toString('base64'),
        ],
        env: { ONE_KERNEL_LOCK_FILE: file, ONE_KERNEL_LOCK_MODE: mode },
      }
    : { command: 'perl', args: ['-e', LOCK_PERL, file, mode], env: {} }
}

async function acquire(file: string, mode: LockMode, startTimeoutMs?: number) {
  mkdirSync(dirname(file), { recursive: true })
  const holder = lockHolder(file, mode, process.platform)
  const child = spawn(holder.command, holder.args, {
    env: { ...process.env, ...holder.env },
    stdio: ['pipe', 'pipe', 'pipe'],
    windowsHide: true,
  })
  let stderr = ''
  child.stderr.on('data', (chunk: Buffer) => (stderr += chunk.toString()))
  const held = await new Promise<boolean>((resolve, reject) => {
    // once the start timeout fires it alone settles the caller, after the
    // holder's tree is gone: a late ready line, error or close must not win.
    let stopping = false
    const timer =
      startTimeoutMs === undefined
        ? undefined
        : setTimeout(() => {
            stopping = true
            const message = `lock ${file} did not start${stderr ? `: ${stderr.trim()}` : ''}`
            terminateProcessTree(child).then(
              () => reject(new Error(message)),
              (error: unknown) =>
                reject(
                  new Error(`${message}\nprocess tree teardown failed: ${String(error)}`),
                ),
            )
          }, startTimeoutMs)
    let out = ''
    child.stdout.on('data', (chunk: Buffer) => {
      if (stopping) return
      out += chunk.toString()
      if (!out.includes('\n')) return
      clearTimeout(timer)
      resolve(out.startsWith('ready'))
    })
    child.once('error', (error) => {
      clearTimeout(timer)
      if (stopping) return
      reject(error)
    })
    child.once('close', (code) => {
      clearTimeout(timer)
      if (stopping) return
      reject(
        new Error(
          `lock ${file} exited ${code ?? 'unknown'}${stderr ? `: ${stderr.trim()}` : ''}`,
        ),
      )
    })
  })
  return {
    held,
    release: async () => {
      child.stdin.end()
      await new Promise<void>((resolve) => child.once('close', () => resolve()))
    },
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

// the same holder for synchronous code: its ready line goes to a file read
// between short sleeps, and killing the holder releases the lock. a caller
// that dies closes the holder's stdin, which releases it the same way.
export function holdKernelLockSync(file: string, timeoutMs: number): () => void {
  const release = holdKernelLockSyncMode(file, timeoutMs, 'wait')
  if (!release) throw new Error(`lock ${file} was not acquired`)
  return release
}

// a busy lock answers at once; the bound only covers starting the helper.
export function tryHoldKernelLockSync(file: string): (() => void) | undefined {
  return holdKernelLockSyncMode(file, 10_000, 'try')
}

function holdKernelLockSyncMode(
  file: string,
  timeoutMs: number,
  mode: Exclude<LockMode, 'shared'>,
): (() => void) | undefined {
  mkdirSync(dirname(file), { recursive: true })
  const ready = `${file}.${randomUUID()}.ready`
  const out = openSync(ready, 'w+')
  rmSync(ready)
  const holder = lockHolder(file, mode, process.platform)
  const child = spawn(holder.command, holder.args, {
    env: { ...process.env, ...holder.env },
    stdio: ['pipe', out, 'ignore'],
    windowsHide: true,
  })
  const release = () => {
    child.kill('SIGKILL')
    closeSync(out)
  }
  const pause = new Int32Array(new SharedArrayBuffer(4))
  const output = Buffer.alloc(16)
  const deadline = Date.now() + timeoutMs
  let pollMs = 5
  while (true) {
    const result = output.toString('utf8', 0, readSync(out, output, 0, output.length, 0))
    if (result.startsWith('ready')) return release
    if (result.startsWith('busy')) {
      release()
      return undefined
    }
    if (Date.now() > deadline) {
      release()
      throw new Error(`lock ${file} not acquired within ${timeoutMs}ms`)
    }
    Atomics.wait(pause, 0, 0, pollMs)
    pollMs = Math.min(200, pollMs * 2)
  }
}

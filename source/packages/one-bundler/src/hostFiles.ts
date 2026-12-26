import {
  copyFileSync,
  readdirSync,
  renameSync,
  rmSync,
  statSync,
  symlinkSync,
} from 'node:fs'
import { rename, rm } from 'node:fs/promises'

// a watched folder can disappear or become a file before the event is delivered
function watchRead<T>(read: () => T) {
  try {
    return read()
  } catch (error) {
    if (
      error instanceof Error &&
      'code' in error &&
      (error.code === 'ENOENT' || error.code === 'ENOTDIR')
    )
      return
    throw error
  }
}

export function watchStat(path: string) {
  return watchRead(() => statSync(path, { throwIfNoEntry: false, bigint: true }))
}

export function directoryEntries(path: string) {
  return watchRead(() => readdirSync(path, { withFileTypes: true }))
}

export function watchRevision(path: string) {
  const stat = watchStat(path)
  if (!stat) return ''
  if (!stat.isDirectory()) return `${stat.ino}:${stat.mtimeNs}:${stat.size}`
  const entries = directoryEntries(path)
  if (!entries) return ''
  // an empty directory differs from a missing one, and a folder can replace a namesake file
  const names = entries.map((entry) =>
    entry.isDirectory() ? entry.name + '/' : entry.name,
  )
  return '/' + names.sort().join('\0')
}

// Windows refuses to delete a file another process still holds open, an antivirus scan
// included, until it closes it: the codes Node's `maxRetries` retries, an option Bun ignores
export const heldRemoveCodes: ReadonlySet<string> = new Set([
  'EBUSY',
  'EPERM',
  'ENOTEMPTY',
  'EMFILE',
  'ENFILE',
])

// a rename over an open target fails with EPERM or EACCES on Windows; ENOTEMPTY and EEXIST
// mean the target folder already holds files, which no wait clears
export const heldRenameCodes: ReadonlySet<string> = new Set(['EBUSY', 'EPERM', 'EACCES'])

export type Retries = { readonly attempts: number; readonly delay: number }

// Node's default retry delay, waited once more before each further try, as its rm does
const retries: Retries = { attempts: 10, delay: 100 }

export type RemoveOptions = { readonly recursive?: boolean; readonly force?: boolean }

function isRetried(error: unknown, codes: ReadonlySet<string>) {
  return (
    error instanceof Error &&
    'code' in error &&
    typeof error.code === 'string' &&
    codes.has(error.code)
  )
}

export function retryingSync<T>(
  operation: () => T,
  wait: (milliseconds: number) => void,
  codes: ReadonlySet<string>,
  { attempts, delay }: Retries = retries,
): T {
  for (let attempt = 1; ; attempt++) {
    try {
      return operation()
    } catch (error) {
      if (attempt > attempts || !isRetried(error, codes)) throw error
      wait(attempt * delay)
    }
  }
}

export async function retrying<T>(
  operation: () => Promise<T>,
  wait: (milliseconds: number) => Promise<void>,
  codes: ReadonlySet<string>,
  { attempts, delay }: Retries = retries,
): Promise<T> {
  for (let attempt = 1; ; attempt++) {
    try {
      return await operation()
    } catch (error) {
      if (attempt > attempts || !isRetried(error, codes)) throw error
      await wait(attempt * delay)
    }
  }
}

const block = (milliseconds: number) => {
  Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, milliseconds)
}

const sleep = (milliseconds: number) =>
  new Promise<void>((resolve) => setTimeout(resolve, milliseconds))

export function removeRetryingSync(path: string, options?: RemoveOptions) {
  retryingSync(() => rmSync(path, options), block, heldRemoveCodes)
}

export function removeRetrying(path: string, options?: RemoveOptions) {
  return retrying(() => rm(path, options), sleep, heldRemoveCodes)
}

export function renameRetryingSync(from: string, to: string) {
  retryingSync(() => renameSync(from, to), block, heldRenameCodes)
}

export function renameRetrying(from: string, to: string) {
  return retrying(() => rename(from, to), sleep, heldRenameCodes)
}

// a symlink needs Developer Mode or an elevated process on Windows, so a file is copied there
export function fileLinkKind(platform: NodeJS.Platform) {
  return platform === 'win32' ? 'copy' : 'symlink'
}

export function linkFile(source: string, target: string, platform: NodeJS.Platform) {
  if (fileLinkKind(platform) === 'copy') copyFileSync(source, target)
  else symlinkSync(source, target)
}

import {
  copyFileSync,
  linkSync,
  lstatSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  symlinkSync,
  watch,
  writeFileSync,
  type FSWatcher,
} from 'node:fs'
import { mkdir, mkdtemp, readdir, rename, rm } from 'node:fs/promises'
import { basename, dirname, join, relative, sep } from 'node:path'

// inside jest node's own errors belong to another realm, so they are not of its Error
export const errorCode = (error: unknown) =>
  typeof error === 'object' && error !== null && 'code' in error ? error.code : undefined

// a watched folder can disappear or become a file before the event is delivered
function watchRead<T>(read: () => T) {
  try {
    return read()
  } catch (error) {
    const code = errorCode(error)
    if (
      code === 'ENOENT' ||
      code === 'ENOTDIR' ||
      (process.platform === 'win32' && code === 'EPERM')
    )
      return
    throw error
  }
}

export function watchStat(path: string) {
  return watchRead(() => statSync(path, { throwIfNoEntry: false, bigint: true }))
}

// a watch follows the old directory when a checkout replaces it. while the path
// is missing, watch the nearest parent for its return.
export function watchFolder(
  path: string,
  changed: (event: 'rename' | 'change', filename: string | null) => void,
) {
  let active: FSWatcher | undefined
  function attach(recheck = true): void {
    for (let dir = path; ; dir = dirname(dir)) {
      const child = dir === path ? '' : relative(dir, path).split(sep)[0]
      const own = basename(dir)
      const watcher = watchRead(() => {
        if (!watchStat(dir)?.isDirectory()) return
        return watch(dir, (event, name) => {
          if (active !== watcher) return
          if (child) {
            if (name && name !== child && name !== own) return
          } else if (event !== 'rename' || (name && name !== own)) {
            changed(event, name)
            return
          }
          reconnect()
        })
      })
      if (!watcher) {
        if (dirname(dir) === dir) throw new Error(`Cannot watch ${path}`)
        continue
      }
      function reconnect() {
        if (active !== watcher) return
        active?.close()
        attach()
        changed('rename', null)
      }
      active = watcher
      watcher.once('error', reconnect)
      // check once for a race with opening the parent. on Windows a pending
      // deletion can leave a directory readable but reject a watch with EPERM.
      if (recheck && child && watchStat(join(dir, child))?.isDirectory()) {
        watcher.close()
        return attach(false)
      }
      return
    }
  }
  attach()
  return {
    close() {
      active?.close()
      active = undefined
    },
  }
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
  const code = errorCode(error)
  return typeof code === 'string' && codes.has(code)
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

// only a missing file is unlocked. an interrupted writer can leave an empty file.
export function storeLockOwner(lock: string) {
  try {
    return readFileSync(lock, 'utf8')
  } catch (error) {
    if (errorCode(error) === 'ENOENT') return
    throw error
  }
}

const unsupportedLinkCodes = new Set(['ENOTSUP', 'EOPNOTSUPP', 'EPERM', 'ENOSYS'])

// publish the pid and take the lock in one step
export function takeStoreLock(lock: string) {
  const claim = lock + '.' + crypto.randomUUID()
  writeFileSync(claim, String(process.pid), { flag: 'wx' })
  try {
    linkSync(claim, lock)
    return true
  } catch (error) {
    if (errorCode(error) === 'EEXIST') return false
    if (unsupportedLinkCodes.has(String(errorCode(error)))) {
      try {
        writeFileSync(lock, String(process.pid), { flag: 'wx' })
        return true
      } catch (fallback) {
        if (errorCode(fallback) === 'EEXIST') return false
        throw fallback
      }
    }
    throw error
  } finally {
    removeRetryingSync(claim, { force: true })
  }
}

// signal 0 checks a pid without signalling it. EPERM names a live process another user owns.
export function storeLockOwnerLives(owner: string) {
  const pid = Number(owner)
  if (!Number.isSafeInteger(pid) || pid <= 0) return false
  try {
    process.kill(pid, 0)
    return true
  } catch (error) {
    if (errorCode(error) === 'ESRCH') return false
    if (errorCode(error) === 'EPERM') return true
    throw error
  }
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

export async function stageBuild(
  destination: string,
  mode: 'merge' | 'merge-root' | 'replace',
  build: (staged: string, work: string) => Promise<unknown>,
) {
  const parent = dirname(destination)
  await mkdir(parent, { recursive: true })
  const work = await mkdtemp(join(parent, '.one-build-'))
  const staged = join(work, 'new')
  const undo: (() => Promise<void>)[] = []

  async function publish(source: string, to: string, backup: string) {
    const existing = lstatSync(to, { throwIfNoEntry: false })
    if (existing && mode !== 'replace') {
      const directory = lstatSync(source).isDirectory()
      if (directory !== existing.isDirectory())
        throw new Error(`build output conflicts with existing path: ${to}`)
      if (directory && (source === staged || mode === 'merge')) {
        const entries = await readdir(source)
        // publish the version marker after its assets
        entries.sort(
          (a, b) => Number(a === 'version.json') - Number(b === 'version.json'),
        )
        for (const name of entries)
          await publish(join(source, name), join(to, name), join(backup, name))
        return
      }
    }
    if (existing) {
      await mkdir(dirname(backup), { recursive: true })
      await renameRetrying(to, backup)
      undo.push(() => renameRetrying(backup, to))
    }
    await renameRetrying(source, to)
    undo.push(() => renameRetrying(to, source))
  }

  let recovered = true
  try {
    await build(staged, work)
    await publish(staged, destination, join(work, 'previous'))
  } catch (error) {
    try {
      for (const restore of undo.reverse()) await restore()
    } catch (rollbackError) {
      recovered = false
      throw new AggregateError(
        [error, rollbackError],
        `build recovery files are in ${work}`,
      )
    }
    throw error
  } finally {
    if (recovered) await removeRetrying(work, { recursive: true, force: true })
  }
  return destination
}

// a symlink needs Developer Mode or an elevated process on Windows, so a file is copied there
export function fileLinkKind(platform: NodeJS.Platform) {
  return platform === 'win32' ? 'copy' : 'symlink'
}

export function linkFile(source: string, target: string, platform: NodeJS.Platform) {
  if (fileLinkKind(platform) === 'copy') copyFileSync(source, target)
  else symlinkSync(source, target)
}

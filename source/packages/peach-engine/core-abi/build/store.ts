import {
  existsSync,
  mkdirSync,
  mkdtempDisposableSync,
  readdirSync,
  readFileSync,
  realpathSync,
  rmSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { join, posix } from 'node:path'
import {
  removeRetryingSync,
  renameRetryingSync,
} from '../../../one-bundler/src/hostFiles'
import { posixSeparators } from '../../../one-bundler/src/hostPaths'
import { hashFileBytes } from './file-hash'
import { iosFleetObjects } from './ios-fleet-objects'
import { storeLockOwner, storeLockOwnerLives, takeStoreLock } from './store-lock'
import type { Hash } from 'node:crypto'

// plans/one/one-v3/host-build.md
const store =
  process.env.PEACH_MODULE_STORE ?? join(homedir(), 'builders/cache/peach-modules')
const unused = 3 * 24 * 60 * 60 * 1000

export function hashTree(hash: Hash, root: string, include?: (file: string) => boolean) {
  for (const file of readdirSync(root, { recursive: true, encoding: 'utf8' }).sort()) {
    if (include && !include(file)) continue
    const path = join(root, file)
    if (statSync(path).isFile()) hashFileBytes(hash.update(file).update('\0'), path)
  }
}

// the paths a compiler's make-format dependency file lists, in their `/` form: a compiler
// escapes only a space and a `#` with `\`, which a Windows path holds as its separator
export function dependencyPaths(file: string) {
  const text = readFileSync(file, 'utf8').replaceAll(/\\\r?\n/g, ' ')
  return (text.slice(text.indexOf(': ') + 2).match(/(?:\\.|[^\s])+/g) ?? []).map(
    (encoded) => posixSeparators(encoded.replaceAll(/\\([ #])/g, '$1')),
  )
}

function holds<Field extends string>(
  value: unknown,
  fields: readonly Field[],
): value is Record<Field, string[]> {
  return (
    typeof value === 'object' &&
    value !== null &&
    fields.every((field) => {
      const list: unknown = Reflect.get(value, field)
      return Array.isArray(list) && list.every((item) => typeof item === 'string')
    })
  )
}

// where an absolute path starts in a stored item, a path or a flag that ends in one
const absolutePath = /(?:[A-Za-z]:)?\//

function isWithin(path: string, directory: string) {
  const posixDirectory = posixSeparators(directory)
  const posixPath = posixSeparators(path)
  return posixPath === posixDirectory || posixPath.startsWith(posixDirectory + '/')
}

// an item below an earlier store root, named by this module's folder, moved below this one
export function relocateStoredItem(item: string, directory: string): string {
  if (isWithin(item, directory)) return item
  const path = posixSeparators(item)
  const leaf = posix.basename(posixSeparators(directory))
  const start = absolutePath.exec(path)?.index
  if (start === undefined) return item
  if (start === 0 && path.endsWith('/' + leaf)) return directory
  const marker = '/' + leaf + '/'
  const index = path.indexOf(marker)
  if (index < start) return item
  return item.slice(0, start) + directory + '/' + path.slice(index + marker.length)
}

function removeOnExit(path: string) {
  return {
    [Symbol.dispose]() {
      removeRetryingSync(path, { force: true })
    },
  }
}

export async function storedModule<Field extends string>(
  name: string,
  key: string,
  fields: readonly Field[],
  build: (
    directory: string,
    previous: string | undefined,
    previousSiblings: string[],
    restored: boolean,
  ) => Promise<Record<Field, string[]>>,
) {
  mkdirSync(store, { recursive: true })
  // one store reached through two aliases must name every build path the same way,
  // or swift state written under one alias is reused under the other
  const root = realpathSync(store)
  const directory = join(root, name + '-' + key)
  const record = join(directory, 'module.json')
  const lock = directory + '.lock'
  const stale: string[] = []
  let held = lock
  for (;;) {
    if (existsSync(record)) {
      const value: unknown = JSON.parse(readFileSync(record, 'utf8'))
      if (!holds(value, fields)) throw new Error(record + ' does not describe ' + name)
      // receipts carried across hosts or cache roots can name an earlier store path;
      // relocate entries under this module directory before verifying they still exist.
      for (const field of fields) {
        value[field] = value[field].map((item) => relocateStoredItem(item, directory))
      }
      // a receipt whose own artifacts were removed is a miss, rebuilt under the lock below
      const missing = fields.some((field) =>
        value[field].some((path) => isWithin(path, directory) && !existsSync(path)),
      )
      if (missing) {
        removeRetryingSync(record, { force: true })
        continue
      }
      const now = new Date()
      utimesSync(record, now, now)
      utimesSync(directory, now, now)
      return { directory, ...value }
    }
    const owner = storeLockOwner(held)
    if (!owner) {
      const claim = lock + '.' + crypto.randomUUID()
      writeFileSync(claim, String(process.pid))
      using pending = removeOnExit(claim)
      if (takeStoreLock(claim, held)) {
        // the last holder may have finished between the check above and the link
        if (!existsSync(record)) break
        removeRetryingSync(held)
        continue
      }
    } else if (!storeLockOwnerLives(owner)) {
      // a dead build's lock stays as a marker and its successor locks beside it, so no waiter removes a lock
      stale.push(held)
      held += '-' + owner
      continue
    }
    await new Promise((resume) => setTimeout(resume, 500))
  }
  using ownership = removeOnExit(held)
  mkdirSync(directory, { recursive: true })
  // another module's name may extend this one, so a sibling is this name and a key
  const siblings = readdirSync(root)
    .filter(
      (entry) =>
        entry.startsWith(name + '-') && /^[0-9a-f]+$/.test(entry.slice(name.length + 1)),
    )
    .map((entry) => join(root, entry))
  const complete = siblings.flatMap((sibling) => {
    const stamp = statSync(join(sibling, 'module.json'), { throwIfNoEntry: false })
    return stamp && Date.now() - stamp.mtimeMs <= unused
      ? [{ sibling, mtime: stamp.mtimeMs }]
      : []
  })
  const ordered = complete
    .sort((first, second) => second.mtime - first.mtime)
    .map(({ sibling }) => sibling)
  const fleet =
    name.startsWith('one-services-iphone') || name.startsWith('core-ios-')
      ? iosFleetObjects(directory, name, key)
      : undefined
  const restored = await fleet?.restore()
  using seed =
    fleet && !restored && !ordered.length
      ? mkdtempDisposableSync(join(directory, '.fleet-'))
      : undefined
  if (seed && (await fleet?.restoreSibling(seed.path))) ordered.push(seed.path)
  const value = await build(directory, ordered[0], ordered, Boolean(restored))
  if (!holds(value, fields)) throw new Error(name + ' built an invalid module receipt')
  if (!restored) await fleet?.publish()
  writeFileSync(record + '.tmp', JSON.stringify(value))
  renameRetryingSync(record + '.tmp', record)
  for (const marker of stale) removeRetryingSync(marker, { force: true })
  for (const sibling of siblings) {
    if (sibling === directory) continue
    const stamp =
      statSync(join(sibling, 'module.json'), { throwIfNoEntry: false }) ??
      statSync(sibling, { throwIfNoEntry: false })
    if (stamp && Date.now() - stamp.mtimeMs > unused && !existsSync(sibling + '.lock'))
      rmSync(sibling, { recursive: true, force: true })
  }
  return { directory, ...value }
}

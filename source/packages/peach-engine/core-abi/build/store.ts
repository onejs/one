import { spawnSync } from 'node:child_process'
import {
  existsSync,
  mkdirSync,
  mkdtempDisposableSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, join } from 'node:path'
import { iosFleetObjects } from './ios-fleet-objects'
import type { Hash } from 'node:crypto'

// plans/one/one-v3/host-build.md
const store =
  process.env.PEACH_MODULE_STORE ?? join(homedir(), 'builders/cache/peach-modules')
const unused = 3 * 24 * 60 * 60 * 1000

export function hashTree(hash: Hash, root: string, include?: (file: string) => boolean) {
  for (const file of readdirSync(root, { recursive: true, encoding: 'utf8' }).sort()) {
    if (include && !include(file)) continue
    const path = join(root, file)
    if (statSync(path).isFile()) hash.update(file).update('\0').update(readFileSync(path))
  }
}

// the paths a compiler's make-format dependency file lists
export function dependencyPaths(file: string) {
  const text = readFileSync(file, 'utf8').replaceAll(/\\\r?\n/g, ' ')
  return (text.slice(text.indexOf(': ') + 2).match(/(?:\\.|[^\s])+/g) ?? []).map(
    (encoded) => encoded.replaceAll(/\\(.)/g, '$1'),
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

function relocateStoredItem(item: string, directory: string): string {
  const leaf = basename(directory)
  const marker = '/' + leaf + '/'
  if (item.startsWith(directory + '/') || item === directory) return item
  if (item.startsWith('/') && item.endsWith('/' + leaf)) return directory
  const index = item.indexOf(marker)
  if (index < 0) return item
  const slash = item.indexOf('/')
  if (slash < 0 || slash > index) return item
  return item.slice(0, slash) + directory + '/' + item.slice(index + marker.length)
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
  // linking a file that already names its owner takes the lock and identifies it in one step
  const claim = lock + '.' + process.pid
  writeFileSync(claim, String(process.pid))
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
        value[field].some(
          (path) => path.startsWith(directory + '/') && !existsSync(path),
        ),
      )
      if (missing) {
        rmSync(record, { force: true })
        continue
      }
      const now = new Date()
      utimesSync(record, now, now)
      utimesSync(directory, now, now)
      rmSync(claim, { force: true })
      return { directory, ...value }
    }
    const owner = spawnSync('cat', [held], { encoding: 'utf8' }).stdout
    if (!owner && spawnSync('ln', [claim, held]).status === 0) {
      // the last holder may have finished between the check above and the link
      if (!existsSync(record)) break
      rmSync(held)
    } else if (owner && spawnSync('kill', ['-0', owner]).status !== 0)
      // a dead build's lock stays as a marker and its successor locks beside it, so no waiter removes a lock
      held += '-' + owner
    else await new Promise((resume) => setTimeout(resume, 500))
  }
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
  renameSync(record + '.tmp', record)
  for (const entry of readdirSync(root))
    if (entry.startsWith(basename(lock))) rmSync(join(root, entry), { force: true })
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

import { readdirSync, statSync } from 'node:fs'
import { join, resolve } from '@one/host-paths/path'

// a directory can go between an event and this read
function entriesOf(path: string) {
  try {
    return readdirSync(path, { withFileTypes: true })
  } catch (error) {
    if (error instanceof Error && 'code' in error && error.code === 'ENOENT') return []
    throw error
  }
}

// a file event is a hint. under load macOS drops events and names the watched
// directory instead of the file, so an event can stand for no edit, or for an
// edit to a file it does not name. a path has changed only when what is on disk
// differs from what was last seen
export function createFileChanges() {
  const seen = new Map<string, string>()
  const read = (path: string) => {
    const stat = statSync(path, { throwIfNoEntry: false })
    if (!stat) return 'missing'
    return stat.isDirectory()
      ? entriesOf(path)
          .map((entry) => entry.name)
          .sort()
          .join('\0')
      : `${stat.ino}:${stat.size}:${stat.mtimeMs}`
  }
  const remember = (path: string) => void seen.set(path, read(path))
  function changed(path: string) {
    const next = read(path)
    if ((seen.get(path) ?? 'missing') === next) return false
    seen.set(path, next)
    return true
  }
  return {
    remember,
    changed,
    // the files of one watched directory that an event there stands for
    in(directory: string, filename: string | null, files: ReadonlySet<string>) {
      const named = filename === null ? undefined : resolve(directory, filename)
      return (named && files.has(named) ? [named] : [...files]).filter(changed)
    },
  }
}

// every file under one directory, and what each event there changed
export function createTreeChanges(
  directory: string,
  included: (path: string) => boolean,
) {
  const changes = createFileChanges()
  let files = new Set<string>()
  function list(from = directory, found = new Set<string>()) {
    for (const entry of entriesOf(from)) {
      const path = join(from, entry.name)
      if (!included(path)) continue
      if (entry.isDirectory()) list(path, found)
      else found.add(path)
    }
    return found
  }
  for (const path of (files = list())) changes.remember(path)
  return (filename: string | null) => {
    const named = filename === null ? undefined : resolve(directory, filename)
    // an edit to a known file needs no look at the rest
    if (named && files.has(named) && statSync(named, { throwIfNoEntry: false }))
      return changes.changed(named) ? { paths: [named], relisted: false } : undefined
    const before = files
    files = list()
    const paths = [...new Set([...before, ...files])].filter(changes.changed)
    if (!paths.length) return
    return { paths, relisted: paths.some((path) => before.has(path) !== files.has(path)) }
  }
}

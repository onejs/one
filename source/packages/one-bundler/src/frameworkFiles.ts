import { join, modulePath, resolve } from '@one/host-paths/path'

// the toolchain finds the framework's own files only through these two functions, so
// a packed compiler or a single executable swaps this module instead of every caller.
// paths are repo-relative: `packages/one-v3/src/router/web`.
const root = resolve(import.meta.dir, '../../..')

// a file named with its extension, such as an asset or a Swift source
export function frameworkFile(path: string) {
  return join(root, path)
}

// a module named without its extension, resolved the way an import would be
export function frameworkModule(path: string) {
  return modulePath(Bun.resolveSync(join(root, path), root))
}

import { posix, win32 } from 'node:path'

export { basename, dirname, extname, isAbsolute } from 'node:path'

// a host path names its folders with `\` on a Windows host; a test on those folders reads the path
// in this form, where `/` separates them on every host
export function posixSeparators(path: string) {
  return path.replaceAll('\\', '/')
}

// `relative` climbs out of its folder with `..`, and on Windows names a folder on another drive
// whole, as an absolute path
export function leavesFolder(relativePath: string) {
  const path = posixSeparators(relativePath)
  return path === '..' || path.startsWith('../') || /^(?:[A-Za-z]:)?\//.test(path)
}

const packageRoot = /^(.*\/node_modules\/(?:@[^/]+\/)?[^/@][^/]*)\//

// the folder of the installed package a module belongs to, `/`-separated on every host
export function installedPackageRoot(file: string) {
  return packageRoot.exec(posixSeparators(file))?.[1]
}

// a module is named by its path with `/` between folders and a Windows volume kept,
// `C:/app/page.tsx`, so a test on its folders reads the same on every host
export function pathFunctions(platform: NodeJS.Platform) {
  if (platform !== 'win32') {
    const same = (path: string) => path
    return {
      join: posix.join,
      resolve: posix.resolve,
      relative: posix.relative,
      modulePath: same,
      moduleId: same,
      hostPath: same,
    }
  }
  return {
    join: (...paths: string[]) => posixSeparators(win32.join(...paths)),
    resolve: (...paths: string[]) => posixSeparators(win32.resolve(...paths)),
    relative: (from: string, to: string) => posixSeparators(win32.relative(from, to)),
    // any path the host names: a real path, a directory entry, an emitted file
    modulePath: (path: string) => posixSeparators(path),
    // what a bundler hands over, where a specifier, a url or a virtual id stays as it is
    moduleId: (name: string) =>
      /^(?:[A-Za-z]:[\\/]|\\\\)/.test(name) ? posixSeparators(name) : name,
    // a module's path in the form the host's own programs name the file
    hostPath: (path: string) =>
      /^(?:[A-Za-z]:\/|\/\/)/.test(path) ? path.replaceAll('/', '\\') : path,
  }
}

export const { join, resolve, relative, modulePath, moduleId, hostPath } = pathFunctions(
  process.platform,
)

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

// a Bun executable serves the files it embeds below this root: `B:/~BUN/root/` on Windows,
// `/$bunfs/root/` on every other host (https://bun.com/docs/bundler/executables)
export function bunEmbeddedRoot(platform: NodeJS.Platform) {
  return platform === 'win32' ? 'B:/~BUN/root/' : '/$bunfs/root/'
}

// whether a module path names a file embedded in the running Bun executable, on any host
export function isBunEmbedded(path: string) {
  const posixPath = posixSeparators(path)
  return posixPath.startsWith('/$bunfs/') || posixPath.startsWith('B:/~BUN/')
}

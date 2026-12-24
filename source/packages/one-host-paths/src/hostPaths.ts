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

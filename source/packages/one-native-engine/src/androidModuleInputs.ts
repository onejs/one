import { extname, isAbsolute, relative, resolve } from 'node:path'
import type { LoadedOneProjectOptions } from '@one/bundler/project-options'

export interface AndroidModuleInputs {
  sources: string[]
  maven: string[]
  archives: string[]
}

export function androidModuleInputs(
  root: string,
  options: LoadedOneProjectOptions,
): AndroidModuleInputs | undefined {
  const native = options.native
  if (!native || !native.androidModules) return
  const modules = native.androidModules
  if (native.reactNative) {
    throw new Error('native.androidModules requires native.reactNative: false')
  }
  function projectFile(path: string) {
    const file = resolve(root, path)
    const fromRoot = relative(root, file)
    if (isAbsolute(path) || fromRoot === '..' || fromRoot.startsWith('../')) {
      throw new Error(`Android module path must be relative to the project: ${path}`)
    }
    return file
  }
  const sources = [...new Set(modules.sources.map(projectFile))].sort()
  if (sources.some((path) => !/\.(?:kt|java)$/.test(path))) {
    throw new Error('native.androidModules.sources accepts .kt and .java files')
  }
  const maven = new Set<string>()
  const archives = new Set<string>()
  for (const dependency of modules.dependencies ?? []) {
    if (/^[\w.-]+:[\w.-]+:[\w.-]+$/.test(dependency)) {
      maven.add(dependency)
    } else if (['.aar', '.jar'].includes(extname(dependency))) {
      archives.add(projectFile(dependency))
    } else {
      throw new Error(`Expected a Maven coordinate or a local AAR or JAR: ${dependency}`)
    }
  }
  return { sources, maven: [...maven], archives: [...archives] }
}

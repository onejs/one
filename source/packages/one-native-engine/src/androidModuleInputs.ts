import { existsSync, readFileSync, realpathSync } from 'node:fs'
import { leavesFolder } from '@one/bundler/host-paths'
import {
  dirname,
  extname,
  isAbsolute,
  join,
  modulePath,
  relative,
  resolve,
} from '@one/bundler/host-paths'
import type {
  LoadedOneProjectOptions,
  OneAndroidModulesOptions,
} from '@one/bundler/project-options'

export interface AndroidModuleInputs {
  sources: string[]
  maven: string[]
  archives: string[]
}

interface DeclaredModules {
  owner: string
  root: string
  modules: OneAndroidModulesOptions
}

const strings = (value: unknown): value is string[] =>
  Array.isArray(value) && value.every((entry) => typeof entry === 'string')

// a dependency declares its own modules under "one": { "androidModules" } in package.json;
// a build that has bundled the app links only the packages it imports
function packageModules(root: string, imported?: readonly string[]): DeclaredModules[] {
  const app = join(root, 'package.json')
  if (!existsSync(app)) return []
  const { dependencies } = JSON.parse(readFileSync(app, 'utf8'))
  const manifests =
    imported?.map((packageRoot) => join(packageRoot, 'package.json')) ??
    Object.keys(dependencies ?? {}).flatMap((dependency) => {
      let directory = root
      while (!existsSync(join(directory, 'node_modules', dependency, 'package.json'))) {
        if (dirname(directory) === directory) return []
        directory = dirname(directory)
      }
      return [join(directory, 'node_modules', dependency, 'package.json')]
    })
  const declared: DeclaredModules[] = []
  for (const manifest of manifests) {
    const { name, one } = JSON.parse(readFileSync(manifest, 'utf8'))
    const modules = one?.androidModules
    if (modules === undefined) continue
    if (
      !strings(modules?.sources) ||
      (modules.dependencies !== undefined && !strings(modules.dependencies))
    ) {
      throw new Error(
        `${name} declares one.androidModules without string arrays for sources and dependencies`,
      )
    }
    declared.push({
      owner: name,
      root: modulePath(realpathSync(dirname(manifest))),
      modules,
    })
  }
  return declared
}

// a path a package declares for its Android modules, resolved inside that package; `relative()`
// names another drive's folder whole
export function packageModuleFile(owner: string, base: string, path: string) {
  const target = resolve(base, path)
  const inside = relative(base, target)
  if (isAbsolute(path) || leavesFolder(inside)) {
    throw new Error(
      `${owner}: Android module path must be relative to its package: ${path}`,
    )
  }
  return target
}

export function androidModuleInputs(
  root: string,
  options: LoadedOneProjectOptions,
  imported?: readonly string[],
): AndroidModuleInputs | undefined {
  const native = options.native
  if (!native) return
  const declared = packageModules(root, imported)
  if (native.androidModules)
    declared.unshift({
      owner: 'native.androidModules',
      root,
      modules: native.androidModules,
    })
  if (!declared.length) return
  if (native.reactNative) {
    throw new Error(
      `${declared.map(({ owner }) => owner).join(', ')} requires native.reactNative: false`,
    )
  }
  const sources = new Set<string>()
  const maven = new Set<string>()
  const archives = new Set<string>()
  for (const { owner, root: base, modules } of declared) {
    const file = (path: string) => packageModuleFile(owner, base, path)
    for (const source of modules.sources) {
      if (!/\.(?:kt|java)$/.test(source)) {
        throw new Error(
          `${owner}: Android module sources must be .kt or .java files: ${source}`,
        )
      }
      sources.add(file(source))
    }
    for (const dependency of modules.dependencies ?? []) {
      if (/^[\w.-]+:[\w.-]+:[\w.-]+$/.test(dependency)) {
        maven.add(dependency)
      } else if (['.aar', '.jar'].includes(extname(dependency))) {
        archives.add(file(dependency))
      } else {
        throw new Error(
          `${owner}: expected a Maven coordinate or a local AAR or JAR: ${dependency}`,
        )
      }
    }
  }
  return { sources: [...sources].sort(), maven: [...maven], archives: [...archives] }
}

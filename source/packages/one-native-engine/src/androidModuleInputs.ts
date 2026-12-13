import { existsSync, readFileSync, realpathSync } from 'node:fs'
import { dirname, extname, isAbsolute, join, relative, resolve } from 'node:path'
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

// a dependency declares its own modules under "one": { "androidModules" } in package.json
function packageModules(root: string): DeclaredModules[] {
  const app = join(root, 'package.json')
  if (!existsSync(app)) return []
  const { dependencies } = JSON.parse(readFileSync(app, 'utf8'))
  const declared: DeclaredModules[] = []
  for (const name of Object.keys(dependencies ?? {})) {
    let directory = root
    while (!existsSync(join(directory, 'node_modules', name, 'package.json'))) {
      if (dirname(directory) === directory) break
      directory = dirname(directory)
    }
    const manifest = join(directory, 'node_modules', name, 'package.json')
    if (!existsSync(manifest)) continue
    const modules = JSON.parse(readFileSync(manifest, 'utf8')).one?.androidModules
    if (modules === undefined) continue
    if (
      !strings(modules?.sources) ||
      (modules.dependencies !== undefined && !strings(modules.dependencies))
    ) {
      throw new Error(
        `${name} declares one.androidModules without string arrays for sources and dependencies`,
      )
    }
    declared.push({ owner: name, root: realpathSync(dirname(manifest)), modules })
  }
  return declared
}

export function androidModuleInputs(
  root: string,
  options: LoadedOneProjectOptions,
): AndroidModuleInputs | undefined {
  const native = options.native
  if (!native) return
  const declared = packageModules(root)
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
    const file = (path: string) => {
      const target = resolve(base, path)
      const inside = relative(base, target)
      if (isAbsolute(path) || inside === '..' || inside.startsWith('../')) {
        throw new Error(
          `${owner}: Android module path must be relative to its package: ${path}`,
        )
      }
      return target
    }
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

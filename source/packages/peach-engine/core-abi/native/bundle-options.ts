import { pathToFileURL } from 'node:url'
import { resolve } from '@one/bundler/host-paths'
import type { CompilerPlugin } from '@one/bundler'

type MacOSSwiftInputs = {
  sources: string[]
  includes: string[]
  staticLibraries: string[]
  dynamicLibraries: string[]
  frameworks: string[]
}

export type NativeBundleOptions = {
  projectRoot: string
  plugins: CompilerPlugin[]
  reactNative?: boolean
  macOSSwift?: MacOSSwiftInputs
  // the app icon a host without a One app config ships: a square image under projectRoot.
  icon?: { source: string; backgroundColor: string }
}

function macOSSwiftInputs(value: unknown): MacOSSwiftInputs | undefined {
  if (value === undefined) return
  if (typeof value !== 'object' || value === null)
    throw new Error('macOSSwift requires Swift and library paths')
  const input = value
  function paths(key: keyof MacOSSwiftInputs): string[] {
    const paths: unknown = Reflect.get(input, key)
    if (paths === undefined) return []
    if (!Array.isArray(paths) || !paths.every((path) => typeof path === 'string'))
      throw new Error(`macOSSwift.${key} requires an array of strings`)
    return paths
  }
  return {
    sources: paths('sources'),
    includes: paths('includes'),
    staticLibraries: paths('staticLibraries'),
    dynamicLibraries: paths('dynamicLibraries'),
    frameworks: paths('frameworks'),
  }
}

function isPluginHook(value: unknown) {
  return (
    typeof value === 'object' &&
    value !== null &&
    Reflect.get(value, 'filter') instanceof RegExp &&
    typeof Reflect.get(value, 'run') === 'function'
  )
}

function isPlugin(value: unknown): value is CompilerPlugin {
  if (typeof value !== 'object' || value === null) return false
  const namespaces: unknown = Reflect.get(value, 'namespaces')
  const resolve: unknown = Reflect.get(value, 'resolve')
  const load: unknown = Reflect.get(value, 'load')
  const transform: unknown = Reflect.get(value, 'transform')
  return (
    typeof Reflect.get(value, 'name') === 'string' &&
    !Reflect.has(value, 'setup') &&
    (namespaces === undefined ||
      (Array.isArray(namespaces) &&
        namespaces.every((name) => typeof name === 'string'))) &&
    (resolve === undefined || typeof resolve === 'function') &&
    (load === undefined || isPluginHook(load)) &&
    (transform === undefined || isPluginHook(transform))
  )
}

export async function nativeBundleOptions(
  path: string | undefined,
  projectRoot: string,
): Promise<NativeBundleOptions> {
  if (!path) return { projectRoot, plugins: [] }
  const module = await import(pathToFileURL(resolve(path)).href)
  const options: unknown = module.default
  if (typeof options !== 'object' || options === null)
    throw new Error('native bundle config requires projectRoot and plugins')
  const root: unknown = Reflect.get(options, 'projectRoot')
  const entries: unknown = Reflect.get(options, 'plugins')
  const reactNative: unknown = Reflect.get(options, 'reactNative')
  if (typeof root !== 'string' || !Array.isArray(entries))
    throw new Error('native bundle config requires projectRoot and plugins')
  if (reactNative !== undefined && typeof reactNative !== 'boolean')
    throw new Error('native bundle config reactNative must be a boolean')
  const plugins: CompilerPlugin[] = []
  for (const plugin of entries) {
    if (!isPlugin(plugin))
      throw new Error('native bundle config requires One compiler plugins')
    plugins.push(plugin)
  }
  return {
    projectRoot: resolve(root),
    plugins,
    reactNative,
    macOSSwift: macOSSwiftInputs(Reflect.get(options, 'macOSSwift')),
    icon: iconInput(Reflect.get(options, 'icon')),
  }
}

function iconInput(value: unknown) {
  if (value === undefined) return
  if (typeof value !== 'object' || value === null)
    throw new Error('native bundle config icon requires source and backgroundColor')
  const source: unknown = Reflect.get(value, 'source')
  const backgroundColor: unknown = Reflect.get(value, 'backgroundColor')
  if (typeof source !== 'string' || typeof backgroundColor !== 'string')
    throw new Error('native bundle config icon requires source and backgroundColor')
  return { source, backgroundColor }
}

import { dirname, hostPath, isAbsolute, moduleId, modulePath } from './hostPaths'
import { mapMaybePromise } from './maybePromise'
import { sourceLoader } from './pipeline'
import { readInlineSourceMap } from './sourceMap'
import type { BuildEnvironment, CompilerPlugin, LoadedModule } from './types'

type PluginTarget = 'bun' | 'node' | 'browser'
type PluginFilter = { filter: RegExp; namespace?: string }
type PluginLoader =
  | 'js'
  | 'jsx'
  | 'ts'
  | 'tsx'
  | 'json'
  | 'jsonc'
  | 'toml'
  | 'yaml'
  | 'xml'
  | 'file'
  | 'napi'
  | 'wasm'
  | 'text'
  | 'css'
  | 'html'
type PluginImportKind =
  | 'import-statement'
  | 'require-call'
  | 'require-resolve'
  | 'dynamic-import'
  | 'import-rule'
  | 'url-token'
  | 'internal'
  | 'entry-point-run'
  | 'entry-point-build'
type PluginResolveResult = { path: string; namespace?: string; external?: boolean }
type PluginLoadResult =
  | {
      contents: string | ArrayBufferView | ArrayBuffer | SharedArrayBuffer
      loader?: PluginLoader
    }
  | { exports: Record<string, unknown>; loader: 'object' }

interface PluginBuilder {
  config: {
    root?: string
    target?: PluginTarget
    define?: Record<string, string>
    entrypoints: string[]
    plugins: BunPlugin[]
  }
  onResolve(
    filter: PluginFilter,
    callback: (args: {
      path: string
      importer: string
      namespace: string
      resolveDir: string
      kind: PluginImportKind
    }) =>
      | PluginResolveResult
      | null
      | undefined
      | Promise<PluginResolveResult | null | undefined>,
  ): this
  onLoad(
    filter: PluginFilter,
    callback: (args: {
      path: string
      namespace: string
      loader: PluginLoader
      defer(): Promise<void>
    }) => PluginLoadResult | void | Promise<PluginLoadResult | void>,
  ): this
}

export interface BunPlugin {
  name: string
  target?: PluginTarget
  setup(builder: PluginBuilder): void | Promise<void>
}

interface UserCompilerPlugin extends CompilerPlugin {
  matchesResolve?: (specifier: string) => boolean
}

function matchingResolvePath(
  specifier: string,
  { namespace = 'file', filter }: Parameters<PluginBuilder['onResolve']>[0],
) {
  const colon = specifier.indexOf(':')
  const prefix = colon > 0 ? specifier.slice(0, colon) : ''
  if (namespace !== 'file' && namespace !== prefix) return
  const path = namespace === 'file' ? specifier : specifier.slice(colon + 1)
  if (filter.test(path)) return path
}

export async function userBunPlugins(
  plugins: readonly BunPlugin[] | undefined,
  root: string,
  target: PluginTarget,
  mode: BuildEnvironment['mode'],
): Promise<UserCompilerPlugin[]> {
  const compilerPlugins: UserCompilerPlugin[] = []
  for (const plugin of plugins ?? []) {
    if (plugin.target && plugin.target !== target) continue
    const resolvers: Parameters<PluginBuilder['onResolve']>[] = []
    const loaders: Parameters<PluginBuilder['onLoad']>[] = []
    const unsupported = (feature: string): never => {
      throw new Error(`${plugin.name}: ${feature} is unavailable in One Bun plugins`)
    }
    const dependencyPaths = (
      paths: unknown,
      field: string,
    ): readonly string[] | undefined => {
      if (paths === undefined) return
      if (
        !Array.isArray(paths) ||
        paths.some((path) => typeof path !== 'string' || !isAbsolute(path))
      ) {
        throw new Error(`${plugin.name}: ${field} must contain absolute paths`)
      }
      return paths.map(modulePath)
    }
    const config = {
      root: hostPath(root),
      target,
      define: { 'process.env.NODE_ENV': JSON.stringify(mode) },
      entrypoints: [],
      plugins: [plugin],
    }
    const builder = {
      config: Object.freeze(config),
      onResolve(constraints, callback) {
        resolvers.push([constraints, callback])
        return this
      },
      onLoad(constraints, callback) {
        loaders.push([constraints, callback])
        return this
      },
      module: () => unsupported('module'),
      onStart: () => unsupported('onStart'),
      onEnd: () => unsupported('onEnd'),
      onBeforeParse: () => unsupported('onBeforeParse'),
    } satisfies PluginBuilder &
      Record<'module' | 'onStart' | 'onEnd' | 'onBeforeParse', () => never>
    await plugin.setup(builder)
    const namespaces = new Set<string>()
    for (const [{ namespace, filter }] of [...resolvers, ...loaders]) {
      if (filter.global || filter.sticky) {
        throw new Error(`${plugin.name}: plugin filter must not be stateful`)
      }
      if (namespace && namespace !== 'file') namespaces.add(namespace)
    }
    compilerPlugins.push({
      name: plugin.name,
      namespaces: [...namespaces],
      matchesResolve: (specifier) =>
        resolvers.some(
          ([constraints]) => matchingResolvePath(specifier, constraints) !== undefined,
        ),
      // a user's plugin meets each file by the name Bun gives it on this host
      resolve(specifier, importerId, _environment, kind) {
        const importer = hostPath(importerId)
        for (const [constraints, callback] of resolvers) {
          const path = matchingResolvePath(specifier, constraints)
          if (path === undefined) continue
          const result = callback({
            path,
            importer,
            namespace: constraints.namespace ?? 'file',
            resolveDir: isAbsolute(importer) ? dirname(importer) : config.root,
            kind:
              kind === 'require'
                ? 'require-call'
                : kind === 'dynamic-import'
                  ? 'dynamic-import'
                  : 'import-statement',
          })
          if (result instanceof Promise) return unsupported('asynchronous onResolve')
          if (!result) continue
          if (result.external || !result.namespace || result.namespace === 'file')
            return {
              kind: 'file',
              path: moduleId(result.path),
              external: result.external,
            }
          return { kind: 'virtual', id: `${result.namespace}:${result.path}` }
        }
      },
    })
    for (const [{ namespace = 'file', filter }, callback] of loaders) {
      const file = namespace === 'file'
      const prefix = `${namespace}:`
      compilerPlugins.push({
        name: plugin.name,
        load: {
          filter: file ? filter : /:/,
          run(id, _environment, kind) {
            if (file ? kind !== 'file' : kind !== 'virtual' || !id.startsWith(prefix))
              return
            const name = file ? id : id.slice(prefix.length)
            if (!filter.test(name)) return
            const path = file ? hostPath(name) : name
            const result = callback({
              path,
              namespace,
              loader: sourceLoader(path) ?? 'js',
              defer: () => unsupported('onLoad.defer'),
            })
            return mapMaybePromise(result, (result): LoadedModule | undefined => {
              if (!result) return
              if (!('contents' in result)) return unsupported('object loader')
              const loader = result.loader ?? sourceLoader(path) ?? 'js'
              if (
                loader !== 'js' &&
                loader !== 'jsx' &&
                loader !== 'ts' &&
                loader !== 'tsx' &&
                loader !== 'json' &&
                loader !== 'css'
              )
                return unsupported(`${loader} loader`)
              const contents =
                typeof result.contents === 'string'
                  ? result.contents
                  : ArrayBuffer.isView(result.contents)
                    ? new Uint8Array(
                        result.contents.buffer,
                        result.contents.byteOffset,
                        result.contents.byteLength,
                      )
                    : new Uint8Array(result.contents)
              const source =
                loader === 'css' || loader === 'json'
                  ? undefined
                  : typeof contents === 'string'
                    ? contents
                    : Buffer.from(contents).toString()
              const mapped =
                source === undefined ? undefined : readInlineSourceMap(source)
              return {
                contents: mapped?.contents ?? contents,
                map: mapped?.map,
                loader,
                watchFiles: dependencyPaths(
                  'watchFiles' in result ? result.watchFiles : undefined,
                  'watchFiles',
                ),
                watchDirectories: dependencyPaths(
                  'watchDirectories' in result ? result.watchDirectories : undefined,
                  'watchDirectories',
                ),
              }
            })
          },
        },
      })
    }
  }
  return compilerPlugins
}

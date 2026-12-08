import { dirname, isAbsolute } from 'node:path'
import { mapMaybePromise } from './maybePromise'
import { sourceLoader } from './pipeline'
import { readInlineSourceMap } from './sourceMap'
import type { CompilerPlugin, LoadedModule } from './types'
import type { BuildConfig, BunPlugin, PluginBuilder } from 'bun'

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
  target: NonNullable<BuildConfig['target']>,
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
      return paths
    }
    const config = { root, target, entrypoints: [], plugins: [plugin] }
    await plugin.setup({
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
    })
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
      resolve(specifier, importer, _environment, kind) {
        for (const [constraints, callback] of resolvers) {
          const path = matchingResolvePath(specifier, constraints)
          if (path === undefined) continue
          const result = callback({
            path,
            importer,
            namespace: constraints.namespace ?? 'file',
            resolveDir: isAbsolute(importer) ? dirname(importer) : root,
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
            return { kind: 'file', path: result.path, external: result.external }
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
            const path = file ? id : id.slice(prefix.length)
            if (!filter.test(path)) return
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

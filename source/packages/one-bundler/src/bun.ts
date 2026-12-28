import { readFileSync } from 'node:fs'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { dirname, hostPath, isAbsolute, modulePath, resolve } from './hostPaths'
import { mapMaybePromise } from './maybePromise'
import { modulePathBuilder, type ModuleBuilder } from './modulePathBuilder'
import { createCompilerPipeline } from './pipeline'
import { parseFlatSourceMap, remapSourceMap } from './sourceMap'
import { virtualNamespace } from './types'
import type { BuildEnvironment, CompilerPlugin, ImportKind, LoadedModule } from './types'
import type { BunPlugin } from 'bun'

export type FileResolutions = {
  requests: Set<string>
  filter: RegExp
}

export function createBunPlugin(
  plugins: readonly CompilerPlugin[],
  environment: BuildEnvironment,
  processModule?: (
    id: string,
    load: () => LoadedModule | Promise<LoadedModule>,
  ) => LoadedModule | Promise<LoadedModule>,
  fileResolutions?: FileResolutions,
) {
  const loadModule = createCompilerPipeline(plugins, environment, (path) =>
    readFileSync(path, 'utf8'),
  )
  // a module's map is generated only when a caller asks for it
  const modules = new Map<string, LoadedModule>()
  const watchFiles = new Map<string, readonly string[]>()
  const watchDirectories = new Map<string, readonly string[]>()
  const load = (id: string, virtual: boolean) => {
    const key = virtual ? `${virtualNamespace}:${id}` : id
    const trackedLoad = () =>
      mapMaybePromise(loadModule(id, virtual), (module) => {
        if (module.watchFiles?.length) watchFiles.set(key, module.watchFiles)
        else watchFiles.delete(key)
        if (module.watchDirectories?.length)
          watchDirectories.set(key, module.watchDirectories)
        else watchDirectories.delete(key)
        return module
      })
    return mapMaybePromise(
      processModule ? processModule(key, trackedLoad) : trackedLoad(),
      (module) => {
        // the client can relink cached modules without calling trackedLoad again.
        modules.set(key, module)
        return { contents: module.contents, loader: module.loader }
      },
    )
  }

  const plugin = {
    name: 'one-compiler',
    setup(host: ModuleBuilder) {
      const builder = modulePathBuilder(host)
      const resolve: Parameters<ModuleBuilder['onResolve']>[1] = ({
        path,
        importer,
        kind,
      }) => {
        const importKind: ImportKind =
          kind === 'import-statement'
            ? 'import'
            : kind === 'require-call'
              ? 'require'
              : kind === 'dynamic-import'
                ? 'dynamic-import'
                : kind
                  ? 'other'
                  : 'unknown'
        for (const plugin of plugins) {
          const result = plugin.resolve?.(path, importer, environment, importKind)
          if (!result) continue
          if (result.kind === 'virtual')
            return { path: result.id, namespace: virtualNamespace }
          if (!result.external && !isAbsolute(result.path)) {
            throw new Error(
              `${plugin.name}: resolved file path must be absolute: ${result.path}`,
            )
          }
          return { path: result.path, external: result.external }
        }
      }
      if (fileResolutions)
        builder.onResolve({ filter: fileResolutions.filter }, (args) => {
          const result = resolve(args)
          // the next build's filter meets the specifier as its module wrote it
          if (result) fileResolutions.requests.add(args.path).add(hostPath(args.path))
          return result
        })
      else builder.onResolve({ filter: /.*/ }, resolve)
      builder.onResolve({ filter: /.*/, namespace: virtualNamespace }, resolve)
      const namespaces = new Set(plugins.flatMap((plugin) => plugin.namespaces ?? []))
      for (const namespace of namespaces) {
        if (namespace === virtualNamespace || namespace === 'file') {
          throw new Error(`reserved plugin namespace: ${namespace}`)
        }
        builder.onResolve({ filter: /.*/, namespace }, ({ path, importer, kind }) =>
          resolve({ path: `${namespace}:${path}`, importer, kind }),
        )
      }
      builder.onLoad({ filter: /.*/, namespace: virtualNamespace }, ({ path }) =>
        load(path, true),
      )
      for (const plugin of plugins) {
        for (const filter of [plugin.load?.filter, plugin.transform?.filter]) {
          if (filter)
            builder.onLoad({ filter, namespace: 'file' }, ({ path }) => load(path, false))
        }
      }
    },
  } satisfies BunPlugin
  function mapOutput(value: unknown, path?: string) {
    const map = parseFlatSourceMap(value)
    // in-memory builds resolve source paths from the working directory.
    const directory = path ? dirname(resolve(path)) : process.cwd()
    const inputs = new Map<string, string>()
    map.sources = map.sources.map((source) => {
      if (
        source === null ||
        (!isAbsolute(source) && /^[a-zA-Z][a-zA-Z\d+.-]*:/.test(source))
      ) {
        const input = source && modules.get(source)?.map
        if (source && input) inputs.set(source, input)
        return source
      }
      const file = resolve(directory, source)
      const url = pathToFileURL(file).href
      const input = modules.get(file)?.map
      if (input) inputs.set(url, input)
      return url
    })
    const output = inputs.size
      ? remapSourceMap(map, (source) => {
          const input = inputs.get(source)
          return input ? { map: input } : undefined
        })
      : map
    output.sources = output.sources.map((source) =>
      source?.startsWith('file:///') ? modulePath(fileURLToPath(source)) : source,
    )
    return output
  }

  function forget(path: string) {
    modules.delete(path)
    watchFiles.delete(path)
    watchDirectories.delete(path)
  }
  return { plugin, mapOutput, watchFiles, watchDirectories, forget }
}

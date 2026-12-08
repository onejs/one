import { isAbsolute } from 'node:path'
import { mapMaybePromise } from './maybePromise'
import {
  virtualNamespace,
  type CompilerPlugin,
  type ImportKind,
  type LoadedModule,
  type ModuleKind,
} from './types'

const virtualPrefix = `${virtualNamespace}:`

export function createModuleGraph(options?: {
  onDependency?: (path: string, directory: boolean) => void
  onDependencyRemoved?: (path: string, directory: boolean) => void
}) {
  const dependencies = new Map<string, Set<string>>()
  const importers = new Map<string, Set<string>>()
  const directories = new Set<string>()

  function record(importer: string, dependency: string, directory = false) {
    if (
      (!isAbsolute(importer) && !importer.startsWith(virtualPrefix)) ||
      (!isAbsolute(dependency) && !dependency.startsWith(virtualPrefix))
    )
      return
    let children = dependencies.get(importer)
    if (!children) dependencies.set(importer, (children = new Set()))
    if (children.has(dependency)) return
    children.add(dependency)
    let parents = importers.get(dependency)
    if (!parents) importers.set(dependency, (parents = new Set()))
    parents.add(importer)
    if (directory) directories.add(dependency)
    options?.onDependency?.(dependency, directory)
  }

  function invalidate(id: string) {
    const affected = new Set<string>()
    const pending = [id]
    while (pending.length) {
      const path = pending.pop()!
      if (affected.has(path)) continue
      affected.add(path)
      for (const importer of importers.get(path) ?? []) pending.push(importer)
    }
    for (const path of affected) {
      for (const dependency of dependencies.get(path) ?? []) {
        const parents = importers.get(dependency)
        parents?.delete(path)
        if (!parents?.size) {
          importers.delete(dependency)
          options?.onDependencyRemoved?.(dependency, directories.delete(dependency))
        }
      }
      dependencies.delete(path)
    }
    return affected
  }

  function invalidateAll() {
    const affected = new Set([...dependencies.keys(), ...importers.keys()])
    dependencies.clear()
    for (const path of importers.keys())
      options?.onDependencyRemoved?.(path, directories.has(path))
    importers.clear()
    directories.clear()
    return affected
  }

  return { record, invalidate, invalidateAll }
}

export function trackModuleGraph(
  plugins: readonly CompilerPlugin[],
  graph: ReturnType<typeof createModuleGraph>,
  resolveDefault: (specifier: string, importer: string, kind: ImportKind) => string,
): CompilerPlugin[] {
  let resolving = false
  const resolver: CompilerPlugin = {
    name: 'one-module-graph',
    namespaces: [...new Set(plugins.flatMap((plugin) => plugin.namespaces ?? []))],
    resolve(specifier, importer, environment, kind) {
      if (resolving) return
      for (const plugin of plugins) {
        const result = plugin.resolve?.(specifier, importer, environment, kind)
        if (!result) continue
        if (result.kind === 'file' && !result.external)
          graph.record(importer, result.path)
        if (result.kind === 'virtual') graph.record(importer, virtualPrefix + result.id)
        return result
      }
      if (!isAbsolute(importer) && !importer.startsWith(virtualPrefix)) return
      try {
        resolving = true
        graph.record(importer, resolveDefault(specifier, importer, kind))
      } catch {
        // the host reports an unresolved import
        return
      } finally {
        resolving = false
      }
    },
  }
  function trackWatchFiles(id: string, kind: ModuleKind, module?: LoadedModule) {
    const importer = kind === 'virtual' ? virtualPrefix + id : id
    for (const file of module?.watchFiles ?? []) {
      graph.record(importer, file)
    }
    for (const directory of module?.watchDirectories ?? []) {
      graph.record(importer, directory, true)
    }
  }

  return [
    resolver,
    ...plugins.map((plugin): CompilerPlugin => {
      const load = plugin.load
      const transform = plugin.transform
      return {
        ...plugin,
        resolve: undefined,
        load: load && {
          ...load,
          run(id, environment, kind) {
            return mapMaybePromise(load.run(id, environment, kind), (result) => {
              trackWatchFiles(id, kind, result)
              return result
            })
          },
        },
        transform: transform && {
          ...transform,
          run(module, id, environment, kind) {
            return mapMaybePromise(
              transform.run(module, id, environment, kind),
              (result) => {
                trackWatchFiles(id, kind, result)
                return result
              },
            )
          },
        },
      }
    }),
  ]
}

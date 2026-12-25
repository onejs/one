import { readFile } from 'node:fs/promises'
import { extname, isAbsolute } from 'node:path'
import { mapMaybePromise } from './maybePromise'
import { SourceEdits } from './sourceEdits'
import { analyzeSource, applySourceEdits } from './sourceSyntax'
import type {
  BuildEnvironment,
  CompilerPlugin,
  LoadedModule,
  ModuleLoader,
} from './types'

export { backgroundWorkerSource } from './backgroundWorker'
export { extractNativeBackground, type NativeBackgroundEntry } from './nativeBackground'
export { oneUI } from './oneUI'

export function sourceLoader(path: string): ModuleLoader | undefined {
  switch (extname(path)) {
    case '.mjs':
    case '.cjs':
    case '.js':
      return 'js'
    case '.jsx':
      return 'jsx'
    case '.ts':
    case '.cts':
    case '.mts':
      return 'ts'
    case '.tsx':
      return 'tsx'
    case '.json':
      return 'json'
    case '.css':
      return 'css'
  }
}

export function createCompilerPipeline(
  plugins: readonly CompilerPlugin[],
  environment: BuildEnvironment,
  readSource: (path: string) => string | Promise<string> = (path) =>
    readFile(path, 'utf8'),
) {
  for (const plugin of plugins) {
    for (const filter of [
      plugin.load?.filter,
      plugin.transform?.filter,
      plugin.syntax?.filter,
    ]) {
      if (filter?.global || filter?.sticky) {
        throw new Error(`${plugin.name}: plugin filter must not be stateful`)
      }
    }
  }

  return function load(
    id: string,
    virtual: boolean,
  ): LoadedModule | Promise<LoadedModule> {
    const kind = virtual ? 'virtual' : 'file'

    function transform(
      index: number,
      module: LoadedModule,
    ): LoadedModule | Promise<LoadedModule> {
      let edits: SourceEdits | undefined
      for (let i = index; i < plugins.length; i++) {
        const plugin = plugins[i]
        const source = module.contents
        if (typeof source === 'string' && plugin.syntax?.filter.test(id)) {
          plugin.syntax.run(
            source,
            id,
            environment,
            kind,
            () => analyzeSource(module, id, source),
            () => (edits ??= new SourceEdits(source)),
          )
        }
        const hook = plugin.transform
        if (!hook?.filter.test(id)) continue
        if (edits?.hasChanged()) module = applySourceEdits(module, id, edits)
        return mapMaybePromise(hook.run(module, id, environment, kind), (result) =>
          transform(i + 1, result ?? module),
        )
      }
      if (edits?.hasChanged()) module = applySourceEdits(module, id, edits)
      for (const file of [
        ...(module.watchFiles ?? []),
        ...(module.watchDirectories ?? []),
      ]) {
        if (!isAbsolute(file))
          throw new Error(`watch file path must be absolute: ${file}`)
      }
      return module
    }

    function findLoad(
      index: number,
      otherFiles = false,
    ): LoadedModule | Promise<LoadedModule> {
      for (let i = index; i < plugins.length; i++) {
        const hook = plugins[i].load
        if (!hook || !(otherFiles ? hook.otherFiles : hook.filter.test(id))) continue
        return mapMaybePromise(hook.run(id, environment, kind), (module) =>
          module ? transform(0, module) : findLoad(i + 1, otherFiles),
        )
      }
      if (virtual || otherFiles) throw new Error(`no plugin loaded ${kind} ${id}`)
      const loader = sourceLoader(id)
      if (!loader) return findLoad(0, true)
      return mapMaybePromise(readSource(id), (contents) =>
        transform(0, { contents, loader }),
      )
    }

    return findLoad(0)
  }
}

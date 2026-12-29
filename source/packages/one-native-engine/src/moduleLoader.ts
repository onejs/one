import type { ModuleDefinition, NativeModule, RefreshRuntime } from './types'

export interface LoadedModule {
  module: NativeModule
  parents: Set<string>
  children: Set<string>
  namespace?: object
  evaluating?: Promise<void>
}

export function createModuleLoader(
  refresh: RefreshRuntime | null,
  loadDeferred?: (id: string) => Promise<void>,
  onImportError?: (error: unknown) => void,
) {
  const definitions = new Map<string, ModuleDefinition>()
  const loaded = new Map<string, LoadedModule>()
  const pendingRefresh = new Map<string, LoadedModule>()
  const declared = refresh && new WeakSet<object>()
  let evaluationDepth = 0

  const requireModule = (id: string, parent?: string): unknown => {
    const definition = definitions.get(id)
    if (!definition) throw new Error(`native module is missing: ${id}`)
    let record = loaded.get(id)
    if (!record) {
      record = { module: { exports: {} }, parents: new Set(), children: new Set() }
      loaded.set(id, record)
      const requireDependency = (specifier: string): unknown => {
        if (!Object.hasOwn(definition.dependencies, specifier)) {
          throw new Error(`unresolved native import ${specifier} in ${id}`)
        }
        const dependency = definition.dependencies[specifier]
        const exports = requireModule(dependency, id)
        if (loaded.get(dependency)?.evaluating)
          throw new Error(
            `native module ${dependency} uses top-level await; import it dynamically from ${id}`,
          )
        return exports
      }
      evaluationDepth++
      try {
        const evaluated = definition.factory.call(
          record.module.exports,
          record.module,
          record.module.exports,
          requireDependency,
          refresh && declared
            ? (type, name) => {
                if (typeof type === 'function') declared.add(type)
                refresh.register(type, `${id} ${name}`)
              }
            : undefined,
          refresh?.createSignatureFunctionForTransform,
          id,
          id.slice(0, id.lastIndexOf('/')),
          (specifier) =>
            Promise.resolve()
              .then(async () => {
                if (!Object.hasOwn(definition.dependencies, specifier)) {
                  throw new Error(`unresolved native import ${specifier} in ${id}`)
                }
                const dependency = definition.dependencies[specifier]
                if (!definitions.has(dependency)) await loadDeferred?.(dependency)
                requireModule(dependency, id)
                await loaded.get(dependency)?.evaluating
                const exports = loaded.get(dependency)?.module.exports
                if (definitions.get(dependency)?.format === 'esm') return exports
                const imported = loaded.get(dependency)
                if (!imported)
                  throw new Error(`native module was not evaluated: ${dependency}`)
                if (!imported.namespace) {
                  const namespace = Object.create(null)
                  Object.defineProperty(namespace, 'default', {
                    value: exports,
                    enumerable: true,
                  })
                  Object.defineProperty(namespace, Symbol.toStringTag, {
                    value: 'Module',
                  })
                  for (const [name, value] of namedExports(exports)) {
                    if (name !== 'default')
                      Object.defineProperty(namespace, name, { value, enumerable: true })
                  }
                  imported.namespace = Object.freeze(namespace)
                }
                return imported.namespace
              })
              .catch((error: unknown) => {
                onImportError?.(error)
                throw error
              }),
          (specifier) =>
            definitions.get(definition.dependencies[specifier])?.format === 'cjs',
        )
        if (evaluated) {
          const pending = record
          pending.evaluating = evaluated.then(
            () => {
              pending.evaluating = undefined
            },
            (error: unknown) => {
              if (loaded.get(id) === pending) loaded.delete(id)
              throw error
            },
          )
        }
        if (refresh) {
          pendingRefresh.set(id, record)
          // react refresh reads re-exports after the import cycle has initialized
          if (evaluationDepth === 1) {
            for (const [moduleId, module] of pendingRefresh) {
              refresh.register(module.module.exports, `${moduleId} %exports%`)
              for (const [name, value] of dataExports(module.module.exports)) {
                refresh.register(value, `${moduleId} %exports% ${name}`)
              }
            }
            pendingRefresh.clear()
          }
        }
      } catch (error) {
        if (evaluationDepth === 1) pendingRefresh.clear()
        loaded.delete(id)
        throw error
      } finally {
        evaluationDepth--
      }
    }
    if (parent) {
      record.parents.add(parent)
      loaded.get(parent)?.children.add(id)
    }
    return record.module.exports
  }

  return {
    definitions,
    loaded,
    declared,
    require: requireModule,
    start(modules: ModuleDefinition[], entry: string) {
      for (const definition of modules) definitions.set(definition.id, definition)
      return requireModule(entry)
    },
    invalidate(id: string) {
      const record = loaded.get(id)
      for (const child of record?.children ?? []) loaded.get(child)?.parents.delete(id)
      loaded.delete(id)
    },
  }
}

// refresh registration never runs a getter, as Metro's does not: an export
// getter can reach native code, such as an SDK global. the compiler registers
// each component it declares with $RefreshReg$.
function dataExports(value: unknown): [string, unknown][] {
  if ((typeof value !== 'object' || value === null) && typeof value !== 'function')
    return []
  return Object.entries(Object.getOwnPropertyDescriptors(value)).flatMap(
    ([name, descriptor]): [string, unknown][] =>
      name !== '__esModule' && descriptor.enumerable && 'value' in descriptor
        ? [[name, descriptor.value]]
        : [],
  )
}

export function namedExports(value: unknown): [string, unknown][] {
  if ((typeof value === 'object' && value !== null) || typeof value === 'function') {
    return Object.entries(value).filter(([name]) => name !== '__esModule')
  }
  return []
}

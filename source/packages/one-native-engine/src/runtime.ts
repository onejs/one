import refreshRuntime from 'react-refresh/runtime'
import { createModuleLoader, namedExports } from './moduleLoader'
import { deferredRouteNativeRevisionParam, deferredRoutePath } from './nativeDevRequest'
import type {
  NativeRuntime,
  RefreshRuntime,
  RefreshUpdate,
  Revision,
  UpdateResult,
} from './types'

export { refreshRuntime }

export function createNativeRuntime(
  refresh: RefreshRuntime,
  refreshRouteRoot?: string,
  routeUrl = refreshRouteRoot ? deferredRoutePath : undefined,
): NativeRuntime {
  let current: Revision = { epoch: '', sequence: 0 }
  let revisionChange: PromiseWithResolvers<void> | undefined
  const refreshListeners = new Set<(update: RefreshUpdate) => boolean>()
  const pendingRoutes = new Map<string, Promise<void>>()

  async function fetchDeferredModule(url: string, id: string) {
    for (;;) {
      const requested = current
      let highest = 0
      for (const { ordinal } of definitions.values())
        if (ordinal !== undefined) highest = Math.max(highest, ordinal)
      const installed = new Uint8Array((highest >> 3) + 1)
      for (const { ordinal } of definitions.values())
        if (ordinal !== undefined) installed[ordinal >> 3] |= 1 << (ordinal & 7)
      const query = new URLSearchParams({
        id,
        epoch: requested.epoch,
        sequence: String(requested.sequence),
        installed: btoa(
          Array.from(installed, (byte) => String.fromCharCode(byte)).join(''),
        ),
      })
      const nativeRevision = globalThis.__oneNativeHost.nativeRevision
      if (nativeRevision !== undefined)
        query.set(deferredRouteNativeRevisionParam, nativeRevision)
      const response = await fetch(url + (url.includes('?') ? '&' : '?') + query)
      if (response.status === 409) {
        const epoch = response.headers.get('one-dev-epoch')
        const sequence = Number(response.headers.get('one-dev-sequence') ?? NaN)
        if (
          epoch !== current.epoch ||
          !Number.isSafeInteger(sequence) ||
          sequence <= requested.sequence
        ) {
          globalThis.__oneNativeHost.reload()
          // the replacement tenant evaluates the import with the new definitions.
          return new Promise<void>(() => {})
        }
        while (current.sequence < sequence) {
          await (revisionChange ??= Promise.withResolvers<void>()).promise
        }
        continue
      }
      const code = await response.text()
      if (requested !== current) continue
      if (!response.ok) throw new Error(code)
      if (globalThis.__oneNativeHost.evaluateChunk) {
        await globalThis.__oneNativeHost.evaluateChunk(code)
      } else {
        void (0, eval)(code)
      }
      return
    }
  }

  const loader = createModuleLoader(
    refresh,
    routeUrl
      ? (id) => {
          const previous = pendingRoutes.get(id)
          if (previous) return previous
          const pending = fetchDeferredModule(routeUrl, id).finally(() =>
            pendingRoutes.delete(id),
          )
          pendingRoutes.set(id, pending)
          return pending
        }
      : undefined,
  )
  const { definitions, loaded, require: requireModule, invalidate } = loader
  let entry = ''
  refresh.injectIntoGlobalHook(globalThis)
  definitions.set('@one/refresh', {
    id: '@one/refresh',
    format: 'cjs',
    dependencies: {},
    factory(module) {
      module.exports = refresh
    },
  })

  // wrapping a hook-using arrow in its refresh signature loses the inferred name.
  // trust compiler registrations, not the loader's automatic registration of every export.
  const isComponent = (value: unknown) =>
    refresh.isLikelyComponentType(value) ||
    (typeof value === 'function' && loader.declared?.has(value))
  const signature = (id: string, exports: unknown): unknown[] | null => {
    if (isComponent(exports)) {
      return [refresh.getFamilyByType(exports)]
    }
    const entries = namedExports(exports)
    const tokens: unknown[] = []
    let components = 0
    for (const [name, value] of entries.sort(([a], [b]) => a.localeCompare(b))) {
      if (isComponent(value)) {
        components++
        tokens.push(name, refresh.getFamilyByType(value))
      } else if (
        refreshRouteRoot &&
        (id.startsWith(`${refreshRouteRoot}/`) ||
          id.startsWith(`${refreshRouteRoot}\\`)) &&
        typeof value === 'function'
      ) {
        const source = value.toString()
        const isStub =
          (name === 'loader' &&
            /^function loader\(\)\s*\{\s*return\s*"(?:[^"\\]|\\.)*";?\s*\}$/.test(
              source,
            )) ||
          (name === 'generateStaticParams' &&
            /^function generateStaticParams\(\)\s*\{\s*\}$/.test(source))
        if (!isStub) return null
        tokens.push(name, source)
      } else return null
    }
    return components ? tokens : null
  }

  return {
    revision: () => ({ ...current }),
    require: (id) => requireModule(id),
    refreshFamily: refresh.getFamilyByType,
    onRefresh(listener) {
      refreshListeners.add(listener)
      return () => refreshListeners.delete(listener)
    },
    register(revision, modules) {
      if (revision.epoch !== current.epoch || revision.sequence !== current.sequence) {
        globalThis.__oneNativeHost.reload()
        return
      }
      for (const module of modules)
        if (!definitions.has(module.id)) definitions.set(module.id, module)
    },
    start(revision, modules, entryId) {
      if (entry) throw new Error('native runtime already started')
      current = { ...revision }
      entry = entryId
      return loader.start(modules, entry)
    },
    apply(revision, modules, removed): UpdateResult {
      if (
        revision.epoch !== current.epoch ||
        revision.sequence !== current.sequence + 1
      ) {
        return { type: 'reload', reason: 'native update revision does not match' }
      }
      if (removed.some((id) => loaded.has(id))) {
        return { type: 'reload', reason: 'an evaluated native module was removed' }
      }
      const before = new Map<string, { parents: string[]; signature: unknown[] | null }>()
      const capture = (id: string) => {
        const record = loaded.get(id)
        if (!record || before.has(id)) return
        before.set(id, {
          parents: [...record.parents],
          signature: signature(id, record.module.exports),
        })
      }
      for (const id of removed) definitions.delete(id)
      for (const definition of modules) definitions.set(definition.id, definition)
      const pending = modules.map(({ id }) => id).filter((id) => loaded.has(id))
      for (const id of pending) capture(id)
      for (const id of pending) invalidate(id)
      const enqueued = new Set(pending)
      const visited = new Set<string>()
      for (const id of pending) {
        if (visited.has(id)) continue
        visited.add(id)
        const next = signature(id, requireModule(id))
        const previous = before.get(id)?.signature
        const parents = before.get(id)?.parents ?? []
        for (const parent of parents) {
          if (loaded.get(parent)?.children.has(id)) loaded.get(id)?.parents.add(parent)
        }
        if (
          previous &&
          next &&
          previous.length === next.length &&
          previous.every((value, i) => value === next[i])
        ) {
          continue
        }
        if (id === entry || !parents.length) {
          return { type: 'reload', reason: `native update reached the app entry: ${id}` }
        }
        for (const parent of parents) {
          if (!enqueued.has(parent)) {
            enqueued.add(parent)
            capture(parent)
            invalidate(parent)
            pending.push(parent)
          }
        }
      }
      current = { ...revision }
      revisionChange?.resolve()
      revisionChange = undefined
      const update = refresh.performReactRefresh()
      if (update) {
        for (const listener of refreshListeners) {
          if (!listener(update)) {
            return { type: 'reload', reason: 'OneDOM component signature changed' }
          }
        }
      }
      return { type: 'refresh' }
    },
  }
}

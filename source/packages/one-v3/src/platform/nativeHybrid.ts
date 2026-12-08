const preparedHybrids = new Set<string>()
const pendingHybridPreparations = new Map<string, Promise<void>>()

export function prepareNativeHybrid(name: string): Promise<void> {
  if (preparedHybrids.has(name)) return Promise.resolve()
  const existing = pendingHybridPreparations.get(name)
  if (existing) return existing
  const prepare: unknown = Reflect.get(globalThis, '__peachPrepareHybridObject')
  if (typeof prepare !== 'function') {
    preparedHybrids.add(name)
    return Promise.resolve()
  }
  const promise = new Promise<void>((resolve, reject) => {
    let settled = false
    const done = (error?: unknown) => {
      if (settled) return
      settled = true
      pendingHybridPreparations.delete(name)
      if (error) {
        reject(error instanceof Error ? error : new Error(String(error)))
        return
      }
      preparedHybrids.add(name)
      resolve()
    }
    const asyncPending: unknown = prepare(name, done)
    if (!asyncPending) done()
  })
  if (!preparedHybrids.has(name)) pendingHybridPreparations.set(name, promise)
  return promise
}

export function createNativeHybrid<T>(
  name: string,
  matches: (value: unknown) => value is T,
): T {
  const proxy: unknown = Reflect.get(globalThis, 'NitroModulesProxy')
  if (
    proxy == null ||
    typeof proxy !== 'object' ||
    !('createHybridObject' in proxy) ||
    typeof proxy.createHybridObject !== 'function'
  ) {
    throw new Error(`native service ${name} is unavailable`)
  }
  const service: unknown = proxy.createHybridObject(name)
  if (!matches(service)) throw new Error(`native service ${name} has an invalid driver`)
  preparedHybrids.add(name)
  return service
}

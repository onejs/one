type DeviceEvent = (...args: unknown[]) => void

const listeners = new Map<string, Set<DeviceEvent>>()
let forward: ((name: string, ...args: unknown[]) => void) | undefined

declare global {
  var __peachCallJSModule: (module: string, method: string, args: unknown[]) => void
  var nativeModuleProxy: Record<string, unknown>
}

globalThis.__peachCallJSModule = (module, method, [name, ...args]) => {
  if (module !== 'RCTDeviceEventEmitter' || method !== 'emit' || typeof name !== 'string')
    throw new Error(`unknown native callable module ${module}.${method}`)
  emitDeviceEvent(name, ...args)
}

export function emitDeviceEvent(name: string, ...args: unknown[]) {
  const subscriptions = listeners.get(name)
  if (subscriptions) for (const listener of [...subscriptions]) listener(...args)
  forward?.(name, ...args)
}

export function listenToDeviceEvent(name: string, listener: DeviceEvent) {
  let subscriptions = listeners.get(name)
  if (!subscriptions) listeners.set(name, (subscriptions = new Set()))
  subscriptions.add(listener)
  return () => {
    if (!subscriptions.delete(listener)) return false
    if (subscriptions.size === 0) listeners.delete(name)
    return true
  }
}

export function forwardDeviceEvents(dispatch: NonNullable<typeof forward>) {
  forward = dispatch
}

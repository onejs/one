import { invokeRuntime, runOnUISync, RuntimeKind } from './worklet-runtime'

globalThis.__RUNTIME_KIND = RuntimeKind.ReactNative
globalThis._WORKLET = false

export { runOnUISync, RuntimeKind }
export const UIRuntimeId = RuntimeKind.UI

export function createSynchronizable<T>(initial: T, _config?: { fixedType?: boolean }) {
  let value = initial
  return {
    __synchronizableRef: true,
    getDirty: () => value,
    getBlocking: () => value,
    setDirty(next: T) {
      value = next
    },
    setBlocking(next: T | ((current: T) => T)) {
      function isUpdate(input: T | ((current: T) => T)): input is (current: T) => T {
        return typeof input === 'function'
      }
      value = isUpdate(next) ? next(value) : next
    },
    // the core's worklets and React share one synchronous runtime.
    lock() {},
    unlock() {},
  }
}

export function createShareable<T>(
  _runtime: number,
  initial: T,
  config?: {
    hostDecorator?(host: { value: T; isHost: true; __shareableRef: true }): unknown
  },
) {
  const host = { value: initial, isHost: true, __shareableRef: true } satisfies {
    value: T
    isHost: true
    __shareableRef: true
  }
  return config?.hostDecorator ? config.hostDecorator(host) : host
}
export const runOnJS =
  <A extends unknown[], R>(fn: (...args: A) => R) =>
  (...args: A) =>
    invokeRuntime(RuntimeKind.ReactNative, fn, args)
export const runOnUI =
  <A extends unknown[], R>(fn: (...args: A) => R) =>
  (...args: A) =>
    invokeRuntime(RuntimeKind.UI, fn, args)
export const executeOnUIRuntimeSync = runOnUI
export function scheduleOnUI<A extends unknown[]>(
  fn: (...args: A) => unknown,
  ...args: A
): void {
  invokeRuntime(RuntimeKind.UI, fn, args)
}
export function scheduleOnRN<A extends unknown[]>(
  fn: (...args: A) => unknown,
  ...args: A
): void {
  invokeRuntime(RuntimeKind.ReactNative, fn, args)
}
export const scheduleOnRuntime = <A extends unknown[]>(
  _runtime: unknown,
  fn: (...args: A) => unknown,
  ...args: A
) => invokeRuntime(RuntimeKind.Worker, fn, args)
export function createWorkletRuntime(
  config?: string | { name?: string; initializer?: () => void },
  initializer?: () => void,
) {
  const runtime = {
    name: typeof config === 'string' ? config : (config?.name ?? 'worklet'),
  }
  const initialize = typeof config === 'object' ? config.initializer : initializer
  if (initialize) invokeRuntime(RuntimeKind.Worker, initialize, [])
  return runtime
}
export const createSerializable = <T>(input: T): T => input
export const makeShareable = createSerializable
export const makeShareableCloneRecursive = createSerializable
export const serializableMappingCache = new WeakMap<object, unknown>()
export { isWorkletFunction } from 'react-native-worklets/src/workletFunction'

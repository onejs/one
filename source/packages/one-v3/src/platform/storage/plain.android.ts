import { createNativeStorage } from './nativeStorage'

declare global {
  function __peachCall(op: 'androidStorage', method: 'get', key: string): [string | null]
  function __peachCall(op: 'androidStorage', method: 'set', key: string, value: string): void
  function __peachCall(op: 'androidStorage', method: 'remove', key: string): void
  function __peachCall(op: 'androidStorage', method: 'keys'): string[]
}

export const Storage = createNativeStorage(() => ({
  getItem: (key) => __peachCall('androidStorage', 'get', key)[0] ?? undefined,
  setItem: (key, value) => __peachCall('androidStorage', 'set', key, value),
  removeItem: (key) => __peachCall('androidStorage', 'remove', key),
  getAllKeys: () => __peachCall('androidStorage', 'keys'),
}))

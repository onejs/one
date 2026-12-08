import { createNativeHybrid } from '../nativeHybrid'
import { createNativeStorage, type StorageDriver } from './nativeStorage'

function isStorageDriver(value: unknown): value is StorageDriver {
  return (
    value != null &&
    typeof value === 'object' &&
    'getItem' in value &&
    typeof value.getItem === 'function' &&
    'setItem' in value &&
    typeof value.setItem === 'function' &&
    'removeItem' in value &&
    typeof value.removeItem === 'function' &&
    'getAllKeys' in value &&
    typeof value.getAllKeys === 'function'
  )
}

export const Storage = createNativeStorage(() =>
  createNativeHybrid('OneStorage', isStorageDriver),
)

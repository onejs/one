import { callAndroidService } from '../androidService'
import type { ProtectedStorePolicy } from './contracts'

const backend = {
  createItem(key: string, value: string, policy: ProtectedStorePolicy) {
    return callAndroidService<void>('ProtectedStore', 'createItem', {
      key,
      value,
      policy,
    })
  },
  getItem(key: string, reason: string, policy: ProtectedStorePolicy) {
    return callAndroidService<string | null>('ProtectedStore', 'getItem', {
      key,
      reason,
      policy,
    })
  },
  updateItem(key: string, value: string, reason: string, policy: ProtectedStorePolicy) {
    return callAndroidService<void>('ProtectedStore', 'updateItem', {
      key,
      value,
      reason,
      policy,
    })
  },
  deleteItem(key: string, reason: string, policy: ProtectedStorePolicy) {
    return callAndroidService<void>('ProtectedStore', 'deleteItem', {
      key,
      reason,
      policy,
    })
  },
}

export function protectedStoreNative() {
  return backend
}

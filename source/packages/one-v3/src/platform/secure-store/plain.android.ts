import { callAndroidService } from '../androidService'
import { createNativeSecureStore, type SecureStoreDriver } from './nativeSecureStore'
import type { SecureStoreOptions } from './types'

export type { SecureStoreAccessibility, SecureStoreOptions } from './types'

interface SecureStoreReply {
  value?: string | null
  error?: string
}

declare global {
  function __peachCall(
    op: 'androidSecureStore',
    method: string,
    options: string,
  ): SecureStoreReply
}

function sync(method: string, key: string, options: SecureStoreOptions, value?: string) {
  const result = __peachCall(
    'androidSecureStore',
    method,
    JSON.stringify({ key, value, ...options }),
  )
  if (result.error !== undefined) throw new Error(result.error)
  return result.value ?? undefined
}

const driver: SecureStoreDriver = {
  async getItem(key, options) {
    return (
      (await callAndroidService<string | null>('SecureStore', 'getItem', {
        key,
        ...options,
      })) ?? undefined
    )
  },
  setItem: (key, value, options) =>
    callAndroidService('SecureStore', 'setItem', { key, value, ...options }),
  deleteItem: (key, options) =>
    callAndroidService('SecureStore', 'deleteItem', { key, ...options }),
  getItemSync: (key, options) => sync('getItem', key, options),
  setItemSync(key, value, options) {
    sync('setItem', key, options, value)
  },
  deleteItemSync(key, options) {
    sync('deleteItem', key, options)
  },
}

export const SecureStore = createNativeSecureStore(() => driver)

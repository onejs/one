import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { createNativeSecureStore, type SecureStoreDriver } from './nativeSecureStore'
import type { SecureStoreOptions } from './types'

export type { SecureStoreAccessibility, SecureStoreOptions } from './types'

function sync(method: string, key: string, options: SecureStoreOptions, value?: string) {
  return (
    callAndroidServiceSync<string | null | undefined>('SecureStore', method, {
      key,
      value,
      ...options,
    }) ?? undefined
  )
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

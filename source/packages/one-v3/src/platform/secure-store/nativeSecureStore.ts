import { rethrowNativeError } from '../nativeError'
import {
  assertSecureStoreKey,
  assertSecureStoreOptions,
  assertSecureStoreValue,
} from './validate'
import type { OneSecureStore } from '../specs/OneSecureStore.nitro'
import type { SecureStoreOptions } from './types'

export type { SecureStoreAccessibility, SecureStoreOptions } from './types'

export type SecureStoreDriver = Pick<
  OneSecureStore,
  'getItem' | 'setItem' | 'deleteItem' | 'getItemSync' | 'setItemSync' | 'deleteItemSync'
>

export function createNativeSecureStore(native: () => SecureStoreDriver) {
  function getItem(key: string, options?: SecureStoreOptions): Promise<string | null> {
    assertSecureStoreKey(key, 'SecureStore.getItem')
    const checked = assertSecureStoreOptions(options, 'SecureStore.getItem')
    return native()
      .getItem(key, checked)
      .then((value) => value ?? null, rethrowNativeError)
  }

  function setItem(
    key: string,
    value: string,
    options?: SecureStoreOptions,
  ): Promise<void> {
    assertSecureStoreKey(key, 'SecureStore.setItem')
    assertSecureStoreValue(value, 'SecureStore.setItem')
    const checked = assertSecureStoreOptions(options, 'SecureStore.setItem')
    return native().setItem(key, value, checked).catch(rethrowNativeError)
  }

  function deleteItem(key: string, options?: SecureStoreOptions): Promise<void> {
    assertSecureStoreKey(key, 'SecureStore.deleteItem')
    const checked = assertSecureStoreOptions(options, 'SecureStore.deleteItem')
    return native().deleteItem(key, checked).catch(rethrowNativeError)
  }

  // the synchronous verbs block the js thread on the keychain or keystore, as
  // expo-secure-store's getItem and setItem do: for values a first render needs
  function getItemSync(key: string, options?: SecureStoreOptions): string | null {
    assertSecureStoreKey(key, 'SecureStore.getItemSync')
    const checked = assertSecureStoreOptions(options, 'SecureStore.getItemSync')
    try {
      return native().getItemSync(key, checked) ?? null
    } catch (error) {
      rethrowNativeError(error)
    }
  }

  function setItemSync(key: string, value: string, options?: SecureStoreOptions): void {
    assertSecureStoreKey(key, 'SecureStore.setItemSync')
    assertSecureStoreValue(value, 'SecureStore.setItemSync')
    const checked = assertSecureStoreOptions(options, 'SecureStore.setItemSync')
    try {
      native().setItemSync(key, value, checked)
    } catch (error) {
      rethrowNativeError(error)
    }
  }

  function deleteItemSync(key: string, options?: SecureStoreOptions): void {
    assertSecureStoreKey(key, 'SecureStore.deleteItemSync')
    const checked = assertSecureStoreOptions(options, 'SecureStore.deleteItemSync')
    try {
      native().deleteItemSync(key, checked)
    } catch (error) {
      rethrowNativeError(error)
    }
  }

  return Object.freeze({
    getItem,
    setItem,
    deleteItem,
    getItemSync,
    setItemSync,
    deleteItemSync,
  })
}

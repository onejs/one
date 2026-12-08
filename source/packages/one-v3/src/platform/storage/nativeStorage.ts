import { rethrowNativeError } from '../nativeError'
import { invalidKey, invalidValue } from './validate'
import type { OneStorage } from '../specs/OneStorage.nitro'

export type StorageDriver = Pick<
  OneStorage,
  'getItem' | 'setItem' | 'removeItem' | 'getAllKeys'
>

export function createNativeStorage(connect: () => StorageDriver) {
  let driver: StorageDriver | undefined

  return Object.freeze({
    getItem(key: string): string | null {
      if (typeof key !== 'string' || key === '') invalidKey('Storage.getItem')
      try {
        return (driver ??= connect()).getItem(key) ?? null
      } catch (error) {
        rethrowNativeError(error)
      }
    },
    setItem(key: string, value: string): void {
      if (typeof key !== 'string' || key === '') invalidKey('Storage.setItem')
      if (typeof value !== 'string') invalidValue('Storage.setItem')
      try {
        ;(driver ??= connect()).setItem(key, value)
      } catch (error) {
        rethrowNativeError(error)
      }
    },
    removeItem(key: string): void {
      if (typeof key !== 'string' || key === '') invalidKey('Storage.removeItem')
      try {
        ;(driver ??= connect()).removeItem(key)
      } catch (error) {
        rethrowNativeError(error)
      }
    },
    getAllKeys(): string[] {
      try {
        return (driver ??= connect()).getAllKeys()
      } catch (error) {
        rethrowNativeError(error)
      }
    },
  })
}

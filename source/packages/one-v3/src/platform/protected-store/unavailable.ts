import {
  ProtectedStoreAuthenticationError,
  ProtectedStoreCancelledError,
  ProtectedStoreExistsError,
  ProtectedStoreNotFoundError,
} from '../errors'
import { missingNativeBuild } from '../nativeError'
import type { ProtectedStorePolicy } from './contracts'

export type { ProtectedStorePolicy }

export const ProtectedStore = Object.freeze({
  CancelledError: ProtectedStoreCancelledError,
  AuthenticationError: ProtectedStoreAuthenticationError,
  NotFoundError: ProtectedStoreNotFoundError,
  ExistsError: ProtectedStoreExistsError,
  createItem: (
    _key: string,
    _value: string,
    _policy: ProtectedStorePolicy,
  ): Promise<void> => Promise.reject(missingNativeBuild('ProtectedStore.createItem')),
  getItem: (
    _key: string,
    _reason: string,
    _policy: ProtectedStorePolicy,
  ): Promise<string | null> =>
    Promise.reject(missingNativeBuild('ProtectedStore.getItem')),
  updateItem: (
    _key: string,
    _value: string,
    _reason: string,
    _policy: ProtectedStorePolicy,
  ): Promise<void> => Promise.reject(missingNativeBuild('ProtectedStore.updateItem')),
  deleteItem: (
    _key: string,
    _reason: string,
    _policy: ProtectedStorePolicy,
  ): Promise<void> => Promise.reject(missingNativeBuild('ProtectedStore.deleteItem')),
})

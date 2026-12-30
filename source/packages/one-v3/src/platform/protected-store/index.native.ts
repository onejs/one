import {
  ProtectedStoreAuthenticationError,
  ProtectedStoreCancelledError,
  ProtectedStoreExistsError,
  ProtectedStoreNotFoundError,
} from '../errors'
import { rethrowNativeError } from '../nativeError'
import { protectedStoreNative as native } from './backend'
import type { ProtectedStorePolicy } from './contracts'

export type { ProtectedStorePolicy }

function createItem(
  key: string,
  value: string,
  policy: ProtectedStorePolicy,
): Promise<void> {
  return native().createItem(key, value, policy).catch(rethrowNativeError)
}

function getItem(
  key: string,
  reason: string,
  policy: ProtectedStorePolicy,
): Promise<string | null> {
  return native()
    .getItem(key, reason, policy)
    .then((value) => value ?? null, rethrowNativeError)
}

function updateItem(
  key: string,
  value: string,
  reason: string,
  policy: ProtectedStorePolicy,
): Promise<void> {
  return native().updateItem(key, value, reason, policy).catch(rethrowNativeError)
}

function deleteItem(
  key: string,
  reason: string,
  policy: ProtectedStorePolicy,
): Promise<void> {
  return native().deleteItem(key, reason, policy).catch(rethrowNativeError)
}

export const ProtectedStore = Object.freeze({
  CancelledError: ProtectedStoreCancelledError,
  AuthenticationError: ProtectedStoreAuthenticationError,
  NotFoundError: ProtectedStoreNotFoundError,
  ExistsError: ProtectedStoreExistsError,
  createItem,
  getItem,
  updateItem,
  deleteItem,
})

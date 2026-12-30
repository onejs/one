import { ContactsNotFoundError, ContactsPermissionError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import { contactsNative as native } from './backend'
import type {
  ContactChanges,
  ContactInfo,
  ContactInput,
  ContactPostalAddress,
  ContactPostalAddressInput,
  ContactsPermissionStatus,
} from './types'

export type {
  ContactChanges,
  ContactInfo,
  ContactInput,
  ContactPostalAddress,
  ContactPostalAddressInput,
  ContactsPermissionStatus,
}

function getPermissionStatus(): ContactsPermissionStatus {
  try {
    return native().getPermissionStatus()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function requestPermission(): Promise<ContactsPermissionStatus> {
  return native().requestPermission().catch(rethrowNativeError)
}

function pickContact(): Promise<ContactInfo | undefined> {
  // Kotlin null arrives as null; the contract resolves undefined on cancel.
  return native()
    .pickContact()
    .then((contact) => contact ?? undefined)
    .catch(rethrowNativeError)
}

function search(name: string, limit = 100): Promise<ContactInfo[]> {
  return native().search(name, limit).catch(rethrowNativeError)
}

function create(input: ContactInput): Promise<string> {
  return native().create(input).catch(rethrowNativeError)
}

function update(identifier: string, changes: ContactChanges): Promise<ContactInfo> {
  return native().update(identifier, changes).catch(rethrowNativeError)
}

function deleteContact(identifier: string): Promise<void> {
  return native().remove(identifier).catch(rethrowNativeError)
}

export const Contacts = Object.freeze({
  PermissionError: ContactsPermissionError,
  NotFoundError: ContactsNotFoundError,
  getPermissionStatus,
  requestPermission,
  pickContact,
  search,
  create,
  update,
  delete: deleteContact,
})

import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { ContactsNotFoundError, ContactsPermissionError } from '../errors'
import type {
  ContactChanges,
  ContactInfo,
  ContactInput,
  ContactsPermissionStatus,
} from './types'

export type * from './types'

const call = <Result>(method: string, options?: object) =>
  callAndroidService<Result>('Contacts', method, options)

export const Contacts = Object.freeze({
  PermissionError: ContactsPermissionError,
  NotFoundError: ContactsNotFoundError,
  getPermissionStatus: (): ContactsPermissionStatus =>
    callAndroidServiceSync('Contacts', 'getPermissionStatus'),
  requestPermission: () => call<ContactsPermissionStatus>('requestPermission'),
  pickContact: () =>
    call<ContactInfo | null>('pickContact').then((contact) => contact ?? undefined),
  search: (name: string, limit = 100) => call<ContactInfo[]>('search', { name, limit }),
  create: (input: ContactInput) => call<string>('create', { input }),
  update: (identifier: string, changes: ContactChanges) =>
    call<ContactInfo>('update', { identifier, changes }),
  delete: (identifier: string) => call<void>('remove', { identifier }),
})

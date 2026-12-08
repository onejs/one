import type {
  ContactChanges,
  ContactInfo,
  ContactInput,
  ContactsPermissionStatus,
} from '../contacts/types'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneContacts extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getPermissionStatus(): ContactsPermissionStatus
  requestPermission(): Promise<ContactsPermissionStatus>
  pickContact(): Promise<ContactInfo | undefined>
  search(name: string, limit: number): Promise<ContactInfo[]>
  create(input: ContactInput): Promise<string>
  update(identifier: string, changes: ContactChanges): Promise<ContactInfo>
  remove(identifier: string): Promise<void>
}

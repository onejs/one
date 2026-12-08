import { createNativeService } from '../serviceDriver.native'
import type { OneContacts } from '../specs/OneContacts.nitro'

let hybrid: OneContacts | undefined

export function contactsNative(): OneContacts {
  hybrid ??= createNativeService<OneContacts>('OneContacts')
  return hybrid
}

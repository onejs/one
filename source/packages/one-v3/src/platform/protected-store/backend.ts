import { createNativeService } from '../serviceDriver.native'
import type { OneProtectedStore } from '../specs/OneProtectedStore.nitro'

let hybrid: OneProtectedStore | undefined

export function protectedStoreNative() {
  return (hybrid ??= createNativeService<OneProtectedStore>('OneProtectedStore'))
}

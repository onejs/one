import { createNativeHybrid } from '../nativeHybrid'
import type { OneProtectedStore } from '../specs/OneProtectedStore.nitro'

let hybrid: OneProtectedStore | undefined

export function protectedStoreNative() {
  return (hybrid ??= createNativeHybrid(
    'OneProtectedStore',
    (driver): driver is OneProtectedStore =>
      driver != null &&
      typeof driver === 'object' &&
      'name' in driver &&
      driver.name === 'OneProtectedStore',
  ))
}

import { createNativeHybrid } from '../nativeHybrid'
import { createNativeSecureStore } from './nativeSecureStore'
import type { OneSecureStore } from '../specs/OneSecureStore.nitro'

function isSecureStoreDriver(value: unknown): value is OneSecureStore {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneSecureStore'
  )
}

let hybrid: OneSecureStore | undefined
export const SecureStore = createNativeSecureStore(
  () => (hybrid ??= createNativeHybrid('OneSecureStore', isSecureStoreDriver)),
)

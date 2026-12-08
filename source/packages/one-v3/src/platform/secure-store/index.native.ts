import { NitroModules } from 'react-native-nitro-modules'
import { createNativeSecureStore } from './nativeSecureStore'
import type { OneSecureStore } from '../specs/OneSecureStore.nitro'

export type { SecureStoreAccessibility, SecureStoreOptions } from './types'

let hybrid: OneSecureStore | undefined
export const SecureStore = createNativeSecureStore(
  () => (hybrid ??= NitroModules.createHybridObject<OneSecureStore>('OneSecureStore')),
)

import { NitroModules } from 'react-native-nitro-modules'
import { createNativeStorage } from './nativeStorage'
import type { OneStorage } from '../specs/OneStorage.nitro'

export const Storage = createNativeStorage(() =>
  NitroModules.createHybridObject<OneStorage>('OneStorage'),
)

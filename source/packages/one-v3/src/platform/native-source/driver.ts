import { NitroModules } from 'react-native-nitro-modules'
import type { OneNativeModules } from '../specs/OneNativeModules.nitro'

export function createNativeSourceDriver(): OneNativeModules {
  return NitroModules.createHybridObject<OneNativeModules>('OneNativeModules')
}

import { NitroModules } from 'react-native-nitro-modules'
import { setSDKNative } from './wire'
import type { OneSDK } from '../specs/OneSDK.nitro'

setSDKNative(() => NitroModules.createHybridObject<OneSDK>('OneSDK'))
export * from './index'

import { createNativeHybrid } from '../nativeHybrid'
import { setSDKNative, type SDKNative } from './wire'

function isSDKNative(value: unknown): value is SDKNative {
  return (
    value != null &&
    typeof value === 'object' &&
    (
      [
        'call',
        'callSync',
        'callAsync',
        'callFunction',
        'observe',
        'subscribe',
      ] satisfies (keyof SDKNative)[]
    ).every((name) => typeof Reflect.get(value, name) === 'function')
  )
}

setSDKNative(() => createNativeHybrid('OneSDK', isSDKNative))
export * from './index'

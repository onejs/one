import { createNativeHybrid } from '../nativeHybrid'
import type { OneNativeModules } from '../specs/OneNativeModules.nitro'

function isNativeSourceDriver(value: unknown): value is OneNativeModules {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneNativeModules'
  )
}

export function createNativeSourceDriver(): OneNativeModules {
  return createNativeHybrid('OneNativeModules', isNativeSourceDriver)
}

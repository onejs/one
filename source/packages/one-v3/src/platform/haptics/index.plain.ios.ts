import { createNativeHybrid } from '../nativeHybrid'
import { createNativeHaptics } from './nativeHaptics'
import type { Haptics as HapticsApi } from './types'

function isHapticsDriver(value: unknown): value is HapticsApi {
  return (
    value != null &&
    typeof value === 'object' &&
    (
      [
        'selection',
        'impact',
        'notification',
        'performAndroidHaptics',
      ] satisfies (keyof HapticsApi)[]
    ).every((name) => typeof Reflect.get(value, name) === 'function')
  )
}

let hybrid: HapticsApi | undefined
export const Haptics = createNativeHaptics(
  () => (hybrid ??= createNativeHybrid('OneHaptics', isHapticsDriver)),
)

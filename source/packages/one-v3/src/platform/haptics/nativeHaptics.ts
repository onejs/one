import { assertAndroidHaptic, assertImpact, assertNotification } from './validation'
import type { Haptics as HapticsApi } from './types'

export function createNativeHaptics(native: () => HapticsApi): HapticsApi {
  return Object.freeze<HapticsApi>({
    selection() {
      native().selection()
    },
    impact(style) {
      assertImpact(style)
      native().impact(style)
    },
    notification(type) {
      assertNotification(type)
      native().notification(type)
    },
    performAndroidHaptics(type) {
      assertAndroidHaptic(type)
      native().performAndroidHaptics(type)
    },
  })
}

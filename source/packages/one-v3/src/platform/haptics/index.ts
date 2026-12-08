import { assertAndroidHaptic, assertImpact, assertNotification } from './validation'
import type {
  AndroidHaptic,
  HapticImpact,
  HapticNotification,
  Haptics as HapticsApi,
} from './types'

export type { AndroidHaptic, HapticImpact, HapticNotification, HapticsApi }

export const Haptics: HapticsApi = Object.freeze({
  selection() {},

  impact(style: HapticImpact) {
    assertImpact(style)
  },

  notification(type: HapticNotification) {
    assertNotification(type)
  },

  performAndroidHaptics(type: AndroidHaptic) {
    assertAndroidHaptic(type)
  },
})

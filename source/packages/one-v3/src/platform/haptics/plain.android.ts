import { createNativeHaptics } from './nativeHaptics'
import type { AndroidHaptic, HapticImpact, HapticNotification } from './types'

declare global {
  function __peachCall(
    op: 'androidHapticFeedback',
    feedback: 'selection' | HapticImpact | AndroidHaptic,
  ): void
}

const driver = {
  selection() {
    __peachCall('androidHapticFeedback', 'selection')
  },
  impact(style: HapticImpact) {
    __peachCall('androidHapticFeedback', style)
  },
  notification(type: HapticNotification) {
    __peachCall('androidHapticFeedback', type === 'success' ? 'confirm' : 'reject')
  },
  performAndroidHaptics(type: AndroidHaptic) {
    __peachCall('androidHapticFeedback', type)
  },
}

export const Haptics = createNativeHaptics(() => driver)

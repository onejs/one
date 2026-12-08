import type { AndroidHaptic, HapticImpact, HapticNotification } from '../haptics/types'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneHaptics extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  selection(): void
  impact(style: HapticImpact): void
  notification(type: HapticNotification): void
  performAndroidHaptics(type: AndroidHaptic): void
}

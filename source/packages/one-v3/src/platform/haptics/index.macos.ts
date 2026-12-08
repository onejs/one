import { unavailableOnMac } from '../nativeError'
import { Haptics as native } from './index.plain.ios'
import { assertAndroidHaptic } from './validation'
import type { Haptics as HapticsApi } from './types'

export const Haptics: HapticsApi = Object.freeze<HapticsApi>({
  ...native,
  performAndroidHaptics(type) {
    assertAndroidHaptic(type)
    throw unavailableOnMac('Haptics.performAndroidHaptics')
  },
})

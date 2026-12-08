import { NitroModules } from 'react-native-nitro-modules'
import { createNativeHaptics } from './nativeHaptics'
import type { OneHaptics } from '../specs/OneHaptics.nitro'
import type {
  AndroidHaptic,
  HapticImpact,
  HapticNotification,
  Haptics as HapticsApi,
} from './types'

export type { AndroidHaptic, HapticImpact, HapticNotification, HapticsApi }

let hybrid: OneHaptics | undefined

export const Haptics: HapticsApi = createNativeHaptics(
  () => (hybrid ??= NitroModules.createHybridObject<OneHaptics>('OneHaptics')),
)

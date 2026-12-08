import type { AppTrackingPermissionStatus } from '../app-tracking/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneAppTracking extends HybridObject<{ ios: 'swift' }> {
  getPermissionStatus(): AppTrackingPermissionStatus
  requestPermission(): Promise<AppTrackingPermissionStatus>
}

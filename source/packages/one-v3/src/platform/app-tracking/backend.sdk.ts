import { oneError } from '../errors'
import { appIsActive, ATTrackingManager, Bundle, trackingUsage } from './sdk'
import type { AppTrackingPermissionStatus } from './contracts'

let pending: Promise<AppTrackingPermissionStatus> | undefined

function status(): AppTrackingPermissionStatus {
  const value = ATTrackingManager.trackingAuthorizationStatus
  return value
}

async function request(): Promise<AppTrackingPermissionStatus> {
  const usage = Bundle.main.object('NSUserTrackingUsageDescription')
  if (typeof usage !== 'string' || !usage.trim()) {
    throw oneError(
      'E_APP_TRACKING_MANIFEST',
      `AppTracking.requestPermission: ${trackingUsage}`,
    )
  }
  const current = status()
  if (current !== 'notDetermined') return current
  if (!(await appIsActive())) {
    throw oneError(
      'E_APP_TRACKING_INACTIVE',
      'AppTracking.requestPermission: request while the app is active',
    )
  }
  return ATTrackingManager.requestTrackingAuthorization()
}

const backend = {
  getPermissionStatus: status,
  requestPermission() {
    return (pending ??= request().finally(() => {
      pending = undefined
    }))
  },
}

export function appTrackingNative() {
  return backend
}

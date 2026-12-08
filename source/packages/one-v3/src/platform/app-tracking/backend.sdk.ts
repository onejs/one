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
    throw Object.assign(new Error(`AppTracking.requestPermission: ${trackingUsage}`), {
      code: 'E_APP_TRACKING_MANIFEST',
    })
  }
  const current = status()
  if (current !== 'notDetermined') return current
  if (!(await appIsActive())) {
    throw Object.assign(
      new Error('AppTracking.requestPermission: request while the app is active'),
      {
        code: 'E_APP_TRACKING_INACTIVE',
      },
    )
  }
  return new Promise((resolve) => {
    ATTrackingManager.requestTrackingAuthorization((value) => {
      resolve(value)
    })
  })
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

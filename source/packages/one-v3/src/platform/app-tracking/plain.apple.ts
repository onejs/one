import { rethrowNativeError } from '../nativeError'
import { appTrackingNative as native } from './backend'
import type { AppTrackingPermissionStatus } from './contracts'

export type { AppTrackingPermissionStatus } from './contracts'

function getPermissionStatus(): AppTrackingPermissionStatus {
  try {
    return native().getPermissionStatus()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function requestPermission(): Promise<AppTrackingPermissionStatus> {
  return native().requestPermission().catch(rethrowNativeError)
}

export const AppTracking = Object.freeze({ getPermissionStatus, requestPermission })

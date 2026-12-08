import type { AppTrackingPermissionStatus } from './contracts'

export type { AppTrackingPermissionStatus } from './contracts'

export const AppTracking = Object.freeze({
  getPermissionStatus: (): AppTrackingPermissionStatus => 'denied',
  requestPermission: (): Promise<AppTrackingPermissionStatus> =>
    Promise.resolve('denied'),
})

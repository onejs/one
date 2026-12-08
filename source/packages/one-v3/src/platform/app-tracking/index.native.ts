import { isAndroid } from '../serviceDriver.native'
import { AppTracking as nativeAppTracking } from './plain.apple'
import { AppTracking as unavailableAppTracking } from './unavailable'
export type * from './contracts'

export const AppTracking: typeof nativeAppTracking = isAndroid()
  ? unavailableAppTracking
  : nativeAppTracking

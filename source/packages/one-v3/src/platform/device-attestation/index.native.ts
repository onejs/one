import { isAndroid } from '../serviceDriver.native'
import { DeviceAttestation as nativeDeviceAttestation } from './plain.apple'
import { DeviceAttestation as unavailableDeviceAttestation } from './unavailable'
export type * from './contracts'

export const DeviceAttestation: typeof nativeDeviceAttestation = isAndroid()
  ? unavailableDeviceAttestation
  : nativeDeviceAttestation

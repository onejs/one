import { callAndroidService, callAndroidServiceSync } from '../androidService'
import type { DeviceAttestationAvailability } from './contracts'

export type { DeviceAttestationAvailability } from './contracts'

export const DeviceAttestation = Object.freeze({
  getAvailability: () =>
    callAndroidServiceSync<DeviceAttestationAvailability>(
      'DeviceAttestation',
      'getAvailability',
    ),
  generateKey: () => callAndroidService<string>('DeviceAttestation', 'generateKey'),
  attestKey: (keyId: string, clientDataHash: string) =>
    callAndroidService<string>('DeviceAttestation', 'attestKey', {
      keyId,
      clientDataHash,
    }),
  generateAssertion: (keyId: string, clientDataHash: string) =>
    callAndroidService<string>('DeviceAttestation', 'generateAssertion', {
      keyId,
      clientDataHash,
    }),
  generateDeviceToken: () =>
    callAndroidService<string>('DeviceAttestation', 'generateDeviceToken'),
})

import { NitroModules } from 'react-native-nitro-modules'
import type { OneDeviceAttestation } from '../specs/OneDeviceAttestation.nitro'

let hybrid: OneDeviceAttestation | undefined

export function deviceAttestationNative(): OneDeviceAttestation {
  hybrid ??= NitroModules.createHybridObject<OneDeviceAttestation>('OneDeviceAttestation')
  return hybrid
}

import type { deviceAttestationNative as Sdk } from './backend.sdk'

export const deviceAttestationNative: typeof Sdk = () =>
  require('./backend.sdk').deviceAttestationNative()

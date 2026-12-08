import type { batteryNative as Sdk } from './backend.sdk.macos'

export const batteryNative: typeof Sdk = () =>
  require('./backend.sdk.macos').batteryNative()

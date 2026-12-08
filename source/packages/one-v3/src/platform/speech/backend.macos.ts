import type { speechNative as Sdk } from './backend.sdk.macos'

export const speechNative: typeof Sdk = () =>
  require('./backend.sdk.macos').speechNative()

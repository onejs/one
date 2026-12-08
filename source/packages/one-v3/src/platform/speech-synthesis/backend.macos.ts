import type { speechSynthesisNative as Sdk } from './backend.sdk.macos'

export const speechSynthesisNative: typeof Sdk = () =>
  require('./backend.sdk.macos').speechSynthesisNative()

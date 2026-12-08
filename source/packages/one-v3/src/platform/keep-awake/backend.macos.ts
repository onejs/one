import type { keepAwakeNative as Sdk } from './backend.sdk.macos'

export const keepAwakeNative: typeof Sdk = () =>
  require('./backend.sdk.macos').keepAwakeNative()

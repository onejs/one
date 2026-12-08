import type { clipboardNative as Sdk } from './backend.sdk.macos'

export const clipboardNative: typeof Sdk = () =>
  require('./backend.sdk.macos').clipboardNative()

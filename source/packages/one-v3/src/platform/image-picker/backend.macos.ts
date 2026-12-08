import type { imagePickerNative as Sdk } from './backend.sdk.macos'

export const imagePickerNative: typeof Sdk = () =>
  require('./backend.sdk.macos').imagePickerNative()

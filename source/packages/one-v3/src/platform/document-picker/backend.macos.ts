import type { documentPickerNative as Sdk } from './backend.sdk.macos'

export const documentPickerNative: typeof Sdk = (verb) =>
  require('./backend.sdk.macos').documentPickerNative(verb)

import type { localAuthenticationNative as Sdk } from './backend.sdk'

export const localAuthenticationNative: typeof Sdk = () =>
  require('./backend.sdk').localAuthenticationNative()

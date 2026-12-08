import type { appTrackingNative as Sdk } from './backend.sdk'

export const appTrackingNative: typeof Sdk = () =>
  require('./backend.sdk').appTrackingNative()

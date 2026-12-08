import type { networkNative as Sdk } from './backend.sdk'

export const networkNative: typeof Sdk = () => require('./backend.sdk').networkNative()

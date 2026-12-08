import type { deviceNative as Sdk } from './backend.sdk'

export const deviceNative: typeof Sdk = () => require('./backend.sdk').deviceNative()

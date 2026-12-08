import type { shareNative as Sdk } from './backend.sdk.macos'

export const shareNative: typeof Sdk = () => require('./backend.sdk.macos').shareNative()

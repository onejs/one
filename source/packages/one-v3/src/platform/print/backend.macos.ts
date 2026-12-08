import type { printNative as Sdk } from './backend.sdk.macos'

export const printNative: typeof Sdk = () => require('./backend.sdk.macos').printNative()

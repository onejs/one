import type { readAppInfo as Sdk } from './backend.sdk'

export const readAppInfo: typeof Sdk = () => require('./backend.sdk').readAppInfo()

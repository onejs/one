import type { calendarNative as Sdk } from './backend.sdk'

export const calendarNative: typeof Sdk = () => require('./backend.sdk').calendarNative()

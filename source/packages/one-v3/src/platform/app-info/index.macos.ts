import { readAppInfo } from './backend'
import { appIdentity } from './identity'
import type { InstalledApp, ReloadableAppInfo as AppInfoApi } from './types'
import type {} from '@one/runtime/native/hostCallContract'

export type { AppInfoApi }

// the running bundle's identity is read once, on first access, and frozen for this process.
let info: InstalledApp | undefined
const read = () => (info ??= readAppInfo())

export const AppInfo: AppInfoApi = Object.freeze({
  ...appIdentity,
  get version() {
    return read().version
  },
  get build() {
    return read().build
  },
  get applicationId() {
    return read().applicationId
  },
  get bundleURL() {
    return __peachCall('bundleURL') || null
  },
  reload() {
    if (typeof window !== 'undefined') window.location?.reload()
  },
})

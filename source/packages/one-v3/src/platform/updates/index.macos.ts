import { unavailableOnMac } from '../nativeError'
import type { UpdatesApi } from './types'

export const Updates: UpdatesApi = Object.freeze({
  isEnabled: false,
  runtimeVersion: null,
  updateId: null,
  isEmbeddedLaunch: false,
  createdAt: null,
  manifest: null,
  async check() {
    throw unavailableOnMac('Updates.check')
  },
  async fetch() {
    throw unavailableOnMac('Updates.fetch')
  },
  getStaged: () => null,
  addStagedListener() {
    throw unavailableOnMac('Updates.addStagedListener')
  },
  async reload() {
    throw unavailableOnMac('Updates.reload')
  },
})

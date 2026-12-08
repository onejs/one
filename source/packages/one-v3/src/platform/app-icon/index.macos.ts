import { unavailableOnMac } from '../nativeError'
import type { AppIcon as AppIconApi } from './unavailable'

export const AppIcon: typeof AppIconApi = Object.freeze({
  async isSupported() {
    return false
  },
  async getCurrentName() {
    return undefined
  },
  async setIcon() {
    throw unavailableOnMac('AppIcon.setIcon')
  },
  list() {
    return []
  },
})

import { unavailableOnMac } from '../nativeError'
import type { Brightness as BrightnessApi } from './index.ts'
import type { BrightnessPermissionResponse } from './types'

const reject = (operation: string) => async () => {
  throw unavailableOnMac(`Brightness.${operation}`)
}

export const Brightness: typeof BrightnessApi = Object.freeze({
  get: reject('get'),
  set: reject('set'),
  getSystem: reject('getSystem'),
  setSystem: reject('setSystem'),
  getSystemMode: reject('getSystemMode'),
  setSystemMode: reject('setSystemMode'),
  isUsingSystem: reject('isUsingSystem'),
  restoreSystem: reject('restoreSystem'),
  async getPermissions(): Promise<BrightnessPermissionResponse> {
    return { status: 'denied', granted: false, canAskAgain: false }
  },
  requestPermissions: reject('requestPermissions'),
  isAvailable: () => false,
  addListener() {
    throw unavailableOnMac('Brightness.addListener')
  },
})

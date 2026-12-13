import { androidListener, callAndroidService } from '../androidService'
import type {
  BrightnessEvent,
  BrightnessMode,
  BrightnessPermissionResponse,
} from './types'

function call<T>(method: string, options?: object) {
  return callAndroidService<T>('Brightness', method, options)
}

const backend = {
  get: () => call<number>('get'),
  set: (value: number) => call<void>('set', { value }),
  getSystem: () => call<number>('getSystem'),
  setSystem: (value: number) => call<void>('setSystem', { value }),
  getSystemMode: () => call<BrightnessMode>('getSystemMode'),
  setSystemMode: (mode: BrightnessMode) => call<void>('setSystemMode', { mode }),
  isUsingSystem: () => call<boolean>('isUsingSystem'),
  restoreSystem: () => call<void>('restoreSystem'),
  getPermissions: () => call<BrightnessPermissionResponse>('getPermissions'),
  requestPermissions: () => call<BrightnessPermissionResponse>('requestPermissions'),
  isAvailable: () => true,
  addListener: androidListener(
    'Brightness',
    (event): event is BrightnessEvent =>
      typeof event === 'object' &&
      event !== null &&
      'brightness' in event &&
      typeof event.brightness === 'number',
  ),
}

export function brightnessNative() {
  return backend
}

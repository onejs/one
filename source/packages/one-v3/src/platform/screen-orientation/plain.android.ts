import { androidListener, callAndroidService } from '../androidService'
import { validateCallback } from '../validateCallback'
import type { ScreenOrientationLock, ScreenOrientationValue } from './contracts'

const listen = androidListener(
  'ScreenOrientation',
  (value): value is ScreenOrientationValue =>
    value === 'portrait' ||
    value === 'portraitUpsideDown' ||
    value === 'landscapeLeft' ||
    value === 'landscapeRight' ||
    value === 'unknown',
)

export const ScreenOrientation = Object.freeze({
  getOrientation: () =>
    callAndroidService<ScreenOrientationValue>('ScreenOrientation', 'getOrientation'),
  lock: (orientation: ScreenOrientationLock) =>
    callAndroidService<ScreenOrientationValue>('ScreenOrientation', 'lock', {
      orientation,
    }),
  unlock: () => callAndroidService<ScreenOrientationValue>('ScreenOrientation', 'unlock'),
  addChangeListener(onChange: (orientation: ScreenOrientationValue) => void) {
    validateCallback(onChange, 'ScreenOrientation.addChangeListener requires a function')
    return listen(onChange)
  },
})

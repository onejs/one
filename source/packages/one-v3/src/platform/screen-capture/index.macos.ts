import { createNativeHybrid } from '../nativeHybrid'
import { createScreenCapture } from './nativeScreenCapture'
import type { OneScreenCapture } from '../specs/OneScreenCapture.nitro'

export type { ScreenCaptureResult, ScreenCaptureState } from './contracts'

let hybrid: OneScreenCapture | undefined
export const { ScreenCapture, usePreventScreenCapture } = createScreenCapture(
  () =>
    (hybrid ??= createNativeHybrid(
      'OneScreenCapture',
      (driver): driver is OneScreenCapture =>
        driver != null &&
        typeof driver === 'object' &&
        'name' in driver &&
        driver.name === 'OneScreenCapture',
    )),
)

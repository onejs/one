import { createNativeService } from '../serviceDriver.native'
import { createScreenCapture } from './nativeScreenCapture'
import type { OneScreenCapture } from '../specs/OneScreenCapture.nitro'

export type { ScreenCaptureResult, ScreenCaptureState } from './contracts'

let hybrid: OneScreenCapture | undefined
export const { ScreenCapture, usePreventScreenCapture } = createScreenCapture(
  () => (hybrid ??= createNativeService<OneScreenCapture>('OneScreenCapture')),
)

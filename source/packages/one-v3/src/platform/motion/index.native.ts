import { MotionPermissionError, type OneError, nativeOneError } from '../errors'
import { createNativeService } from '../serviceDriver.native'
import { validateListener } from './validate'
import type { OneMotion } from '../specs/OneMotion.nitro'
import type { MotionAvailability, MotionReading, MotionSensor } from './contracts'

export type {
  MotionAvailability,
  MotionReading,
  MotionSensor,
  MotionVector,
} from './contracts'

let hybrid: OneMotion | undefined

function native(): OneMotion {
  hybrid ??= createNativeService<OneMotion>('OneMotion')
  return hybrid
}

function getAvailability(): MotionAvailability {
  return native().getAvailability()
}

function addListener(
  sensor: MotionSensor,
  intervalMs: number,
  onReading: (reading: MotionReading) => void,
  onError: (error: OneError) => void,
): () => void {
  validateListener(sensor, intervalMs, onReading, onError)
  return native().addListener(sensor, intervalMs, onReading, (code, message) =>
    onError(nativeOneError(code, message)),
  )
}

export const Motion = Object.freeze({
  PermissionError: MotionPermissionError,
  getAvailability,
  addListener,
})

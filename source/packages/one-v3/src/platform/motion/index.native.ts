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
  onError: (code: string, message: string) => void,
): () => void {
  validateListener(sensor, intervalMs, onReading, onError)
  return native().addListener(sensor, intervalMs, onReading, onError)
}

export const Motion = Object.freeze({ getAvailability, addListener })

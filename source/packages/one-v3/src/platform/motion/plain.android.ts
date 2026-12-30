import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { MotionPermissionError, OneError, oneError } from '../errors'
import { validateListener } from './validate'
import type {
  MotionAvailability,
  MotionReading,
  MotionSensor,
  MotionVector,
} from './contracts'

export type {
  MotionAvailability,
  MotionReading,
  MotionSensor,
  MotionVector,
} from './contracts'

declare global {
  function __peachCall(op: 'androidMotionAvailability'): number
}

let nextListener = 0

function getAvailability(): MotionAvailability {
  const mask = __peachCall('androidMotionAvailability')
  return {
    accelerometer: (mask & 1) !== 0,
    gyroscope: (mask & 2) !== 0,
    magnetometer: (mask & 4) !== 0,
    deviceMotion: (mask & 8) !== 0,
  }
}

function isVector(value: unknown): value is MotionVector {
  return (
    value !== null &&
    typeof value === 'object' &&
    'x' in value &&
    typeof value.x === 'number' &&
    'y' in value &&
    typeof value.y === 'number' &&
    'z' in value &&
    typeof value.z === 'number'
  )
}

function addListener(
  sensor: MotionSensor,
  intervalMs: number,
  onReading: (reading: MotionReading) => void,
  onError: (error: OneError) => void,
): () => void {
  validateListener(sensor, intervalMs, onReading, onError)
  const id = ++nextListener
  let active = true
  const stop = listenToDeviceService(
    `Motion/${id}`,
    (event): event is MotionReading =>
      event !== null &&
      typeof event === 'object' &&
      'sensor' in event &&
      event.sensor === sensor &&
      'timestampMs' in event &&
      typeof event.timestampMs === 'number' &&
      'value' in event &&
      isVector(event.value) &&
      (!('gravity' in event) || isVector(event.gravity)) &&
      (!('userAcceleration' in event) || isVector(event.userAcceleration)) &&
      (!('rotationRate' in event) || isVector(event.rotationRate)) &&
      (!('attitude' in event) || isVector(event.attitude)),
    onReading,
  )
  const start = callAndroidService<null>('Motion', 'listen', { id, sensor, intervalMs })
  void start.catch((error: unknown) => {
    if (!active) return
    active = false
    stop()
    onError(
      error instanceof OneError
        ? error
        : oneError(
            'E_MOTION_STREAM',
            error instanceof Error ? error.message : String(error),
          ),
    )
  })
  return () => {
    if (!active) return
    active = false
    stop()
    void start.then(
      () => callAndroidService('Motion', 'unlisten', { id }),
      () => {},
    )
  }
}

export const Motion = Object.freeze({
  PermissionError: MotionPermissionError,
  getAvailability,
  addListener,
})

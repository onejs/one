import { assertLightSensorListener, assertUpdateInterval } from './validate'
import type { LightSensorSubscription } from './types'

export type { LightSensorMeasurement, LightSensorSubscription } from './types'

// web entry. same signatures as the native entry: the published
// declarations are built from this file and serve both platforms. the
// generic-sensor AmbientLightSensor supplies live lux where the browser
// has it; without it the sensor reads unavailable and listeners never fire.
interface WebLightSensor extends EventTarget {
  readonly illuminance: number
  start(): void
  stop(): void
}

function lightSensorCtor() {
  if (typeof window === 'undefined' || !('AmbientLightSensor' in window)) return
  const ctor = window.AmbientLightSensor
  if (typeof ctor === 'function') return ctor
}

function isLightSensor(value: unknown): value is WebLightSensor {
  return (
    value instanceof EventTarget &&
    'illuminance' in value &&
    'start' in value &&
    typeof value.start === 'function' &&
    'stop' in value &&
    typeof value.stop === 'function'
  )
}

function isAvailable(): boolean {
  return lightSensorCtor() !== undefined
}

function setUpdateInterval(intervalMs: number): void {
  assertUpdateInterval(intervalMs)
}

function addListener(
  listener: (event: { illuminance: number; timestamp: number }) => void,
): LightSensorSubscription {
  assertLightSensorListener(listener)
  const Ctor = lightSensorCtor()
  if (!Ctor) return { remove: () => {} }
  let sensor: WebLightSensor | undefined
  const onReading = () => {
    if (sensor)
      listener({ illuminance: sensor.illuminance, timestamp: Date.now() / 1000 })
  }
  try {
    const candidate: unknown = Reflect.construct(Ctor, [])
    if (!isLightSensor(candidate)) return { remove: () => {} }
    sensor = candidate
    sensor.addEventListener('reading', onReading)
    sensor.start()
  } catch {
    sensor = undefined
    return { remove: () => {} }
  }
  return {
    remove: () => {
      sensor?.removeEventListener('reading', onReading)
      try {
        sensor?.stop()
      } catch {
        return
      } finally {
        sensor = undefined
      }
    },
  }
}

export const LightSensor = Object.freeze({
  isAvailable,
  setUpdateInterval,
  addListener,
})

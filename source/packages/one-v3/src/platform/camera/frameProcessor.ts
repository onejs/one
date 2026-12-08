import type { CameraProps } from './types'

// the worker the compiler split a 'use background' function into
export function processorWorker(processor: CameraProps['frameProcessor'] | undefined) {
  if (!processor) return
  const worker: unknown = Reflect.get(processor, Symbol.for('one.background'))
  if (typeof worker !== 'string')
    throw new TypeError("Camera.frameProcessor must be a 'use background' function")
  return worker
}

export function checkFrameWidth(width: number) {
  if (!Number.isInteger(width) || width <= 0)
    throw new RangeError('Camera.frameWidth must be a positive integer')
}

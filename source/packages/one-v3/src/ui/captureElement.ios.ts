export {
  captureElement,
  type CaptureElementOptions,
  type ElementCapture,
} from './captureElementNative'

// element 0 readies the copier after launch, so the first capture does not stall.
if (typeof __peachCall === 'function')
  __peachCall('captureElement', 0, false, 0, 0, 0, 0, 0)

import type { Rect } from './drawing/contract'

export type CaptureElementOptions = {
  readonly rect?: Rect
  readonly maxDimension?: number
}

export type ElementCapture = {
  readonly image: ImageBitmap
  readonly bounds: Rect
}

// browsers can't read back DOM pixels
export function captureElement(
  _element: Element,
  _options?: CaptureElementOptions,
): Promise<ElementCapture | null> {
  return Promise.resolve(null)
}

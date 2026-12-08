import type { CaptureElementOptions, ElementCapture } from './captureElement'
import type {} from '@one/runtime/native/hostCallContract'

export type { CaptureElementOptions, ElementCapture } from './captureElement'

function hostNode(element: object): number | undefined {
  return 'node' in element && typeof element.node === 'number' && element.node > 0
    ? element.node
    : undefined
}

export function captureElement(
  element: Element,
  options?: CaptureElementOptions,
): Promise<ElementCapture | null> {
  if (typeof __peachCall !== 'function') return Promise.resolve(null)
  const node = hostNode(element)
  if (node === undefined) return Promise.resolve(null)
  const rect = options?.rect
  const hasRect = rect !== undefined
  if (
    hasRect &&
    (!Number.isFinite(rect.x) ||
      !Number.isFinite(rect.y) ||
      !Number.isFinite(rect.width) ||
      !Number.isFinite(rect.height) ||
      rect.width <= 0 ||
      rect.height <= 0)
  ) {
    return Promise.resolve(null)
  }
  const maxDimension =
    options?.maxDimension !== undefined &&
    Number.isFinite(options.maxDimension) &&
    options.maxDimension > 0
      ? options.maxDimension
      : 0
  const capture = () =>
    __peachCall(
      'captureElement',
      node,
      hasRect,
      rect?.x ?? 0,
      rect?.y ?? 0,
      rect?.width ?? 0,
      rect?.height ?? 0,
      maxDimension,
    )
  // undefined: the element had no layer of its own; the host gave it one for the next frame.
  return new Promise((resolve) => {
    const attempt = (framesLeft: number) => {
      const result = capture()
      if (result !== undefined || framesLeft === 0) return resolve(result ?? null)
      requestAnimationFrame(() => attempt(framesLeft - 1))
    }
    attempt(3)
  })
}

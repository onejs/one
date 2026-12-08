import type {} from './hostCallContract'

type InsetsPayload = {
  cornerRadius?: number
  insetTop: number
  insetRight: number
  insetBottom: number
  insetLeft: number
  frameX: number
  frameY: number
  frameWidth: number
  frameHeight: number
}
export type NativeInsetsEvent = { nativeEvent: InsetsPayload }
type NativeSafeAreaEvent = InsetsPayload | { attached: boolean }
const handlers = new Map<number, (event: NativeSafeAreaEvent) => void>()

declare global {
  function __peachCall(
    op: 'safeAreaProvider',
    node: number,
    insets: number,
    attachment: number,
  ): void
  var peachSafeAreaChanged: (node: string, metrics: NativeSafeAreaEvent) => void
}
globalThis.peachSafeAreaChanged = (node, metrics) => handlers.get(Number(node))?.(metrics)

export function observeSafeArea(
  node: number,
  insetsChanged?: (metrics: InsetsPayload) => void,
  attachmentChanged?: (attached: boolean) => void,
) {
  handlers.set(node, (event) => {
    if ('attached' in event) attachmentChanged?.(event.attached)
    else insetsChanged?.(event)
  })
  __peachCall(
    'safeAreaProvider',
    node,
    Number(!!insetsChanged),
    Number(!!attachmentChanged),
  )
  return () => {
    handlers.delete(node)
  }
}

export type SafeAreaEvent = {
  nativeEvent: {
    cornerRadius?: number
    insets: { top: number; right: number; bottom: number; left: number }
    frame: { x: number; y: number; width: number; height: number }
  }
}

export function safeAreaMetrics(value: InsetsPayload): SafeAreaEvent['nativeEvent'] {
  return {
    cornerRadius: value.cornerRadius,
    insets: {
      top: value.insetTop,
      right: value.insetRight,
      bottom: value.insetBottom,
      left: value.insetLeft,
    },
    frame: {
      x: value.frameX,
      y: value.frameY,
      width: value.frameWidth,
      height: value.frameHeight,
    },
  }
}

export function windowSafeAreaMetrics(): SafeAreaEvent['nativeEvent'] {
  const { safeArea, safeAreaCornerRadius, window } = __peachCall('deviceMetrics')
  return {
    insets: safeArea,
    cornerRadius: safeAreaCornerRadius,
    frame: { x: 0, y: 0, width: window.width, height: window.height },
  }
}

import { DrawingCanvas } from '@one/runtime/drawing/canvas'
import type { CanvasProps, DrawingSignal } from './drawing/contract'

export type { CanvasProps } from './drawing/contract'

const noSignals: readonly DrawingSignal[] = []

export function Canvas({ width, height, draw, signals = noSignals, style }: CanvasProps) {
  return (
    <DrawingCanvas
      width={width}
      height={height}
      draw={draw}
      signals={signals}
      style={{ width, height, ...style }}
    />
  )
}

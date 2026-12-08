import { observeDrawing } from '@one/runtime/globals/observe-drawing'
import { useLayoutEffect, useRef } from 'react'
import { Canvas2DContext } from './drawing/webContext'
import type { CanvasProps, DrawingSignal } from './drawing/contract'

export type { CanvasProps } from './drawing/contract'

const noSignals: readonly DrawingSignal[] = []

export function Canvas({ width, height, draw, signals = noSignals, style }: CanvasProps) {
  const element = useRef<HTMLCanvasElement>(null)
  useLayoutEffect(() => {
    if (width <= 0 || height <= 0) return
    const canvas = element.current!
    const scale = window.devicePixelRatio
    canvas.width = Math.round(width * scale)
    canvas.height = Math.round(height * scale)
    const context = canvas.getContext('2d')!
    let frame: number | undefined
    const paint = () => {
      frame = undefined
      context.reset()
      context.scale(scale, scale)
      const drawing = new Canvas2DContext(context)
      draw(drawing)
      drawing.finish()
    }
    paint()
    const stop = observeDrawing(signals, () => {
      if (frame === undefined) frame = requestAnimationFrame(paint)
    })
    return () => {
      if (frame !== undefined) cancelAnimationFrame(frame)
      stop()
    }
  }, [draw, height, signals, width])
  return (
    <canvas
      ref={element}
      style={{ display: 'block', width, height, pointerEvents: 'none', ...style }}
    />
  )
}

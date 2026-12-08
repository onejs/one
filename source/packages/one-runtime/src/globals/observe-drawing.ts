import type { DrawingSignal } from '../../../one-v3/src/ui/drawing/drawingSignal'
export type { DrawingSignal } from '../../../one-v3/src/ui/drawing/drawingSignal'
let nextListener = 1

export function observeDrawing(signals: readonly DrawingSignal[], redraw: () => void) {
  const id = nextListener++
  const unsubscribe = signals.map((signal) => {
    if ('subscribe' in signal) return signal.subscribe(redraw)
    signal.addListener(id, redraw)
    return () => signal.removeListener(id)
  })
  return () => {
    for (const stop of unsubscribe) stop()
  }
}

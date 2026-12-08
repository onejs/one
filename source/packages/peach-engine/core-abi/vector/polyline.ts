import { VectorOp } from '@one/runtime/core/vector/record'
import type { PolylineProps } from '@one/runtime/web/coreContract'

export function polylineVectorRecord(line: PolylineProps): Uint8Array {
  const words = [1, 0, 0, 0, 0, 0, 0, 0, VectorOp.begin, 0]
  if (line.trimStart !== line.trimEnd && line.points.length) {
    line.points.forEach((point, index) =>
      words.push(index ? VectorOp.line : VectorOp.move, 2, point.x, point.y),
    )
    words.push(
      VectorOp.solid,
      4,
      ...line.color,
      VectorOp.stroke,
      6,
      line.width,
      line.cap,
      line.join,
      line.miterLimit,
      1,
      0,
    )
  }
  return new Uint8Array(Float64Array.from(words).buffer)
}

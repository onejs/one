import type { PolylineProps } from '../../web/coreContract'

export function polylineRecord(line: PolylineProps | null): Uint8Array {
  if (!line) return new Uint8Array()
  const words = new Float64Array(11 + line.points.length * 2)
  words.set([
    ...line.color,
    line.width,
    line.cap,
    line.join,
    line.miterLimit,
    line.trimStart,
    line.trimEnd,
    line.points.length,
  ])
  line.points.forEach((point, index) => words.set([point.x, point.y], 11 + index * 2))
  return new Uint8Array(words.buffer)
}

export function readPolylineRecord(bytes: Uint8Array): PolylineProps | null {
  if (!bytes.length) return null
  if (bytes.length < 120 || bytes.length % 8)
    throw new Error('invalid polyline record length')
  const words = new Float64Array(bytes.slice().buffer)
  const cap = words[5],
    join = words[6],
    count = words[10]!
  if (
    (cap !== 0 && cap !== 1 && cap !== 2) ||
    (join !== 0 && join !== 1 && join !== 2) ||
    !Number.isInteger(count) ||
    count < 2 ||
    count > 1 << 20 ||
    words.length !== 11 + count * 2 ||
    !words.every(Number.isFinite) ||
    words.slice(0, 4).some((channel) => channel < 0 || channel > 1) ||
    words[4]! < 0 ||
    words[7]! < 1 ||
    words[8]! < 0 ||
    words[9]! > 1 ||
    words[8]! > words[9]!
  )
    throw new Error('invalid polyline record')
  const points = Array.from({ length: count }, (_, index) => ({
    x: words[11 + index * 2]!,
    y: words[12 + index * 2]!,
  }))
  return {
    color: [words[0]!, words[1]!, words[2]!, words[3]!],
    width: words[4]!,
    cap,
    join,
    miterLimit: words[7]!,
    trimStart: words[8]!,
    trimEnd: words[9]!,
    points,
  }
}

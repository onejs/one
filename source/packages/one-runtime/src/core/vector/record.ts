import {
  VectorOp,
  VectorMaskRegion,
  VectorMaskContent,
  vectorWords,
  type Matrix,
  type VectorRecord,
} from './recordContract'
export * from './recordContract'

export function multiply(a: Matrix, b: Matrix): Matrix {
  return [
    a[0] * b[0] + a[2] * b[1],
    a[1] * b[0] + a[3] * b[1],
    a[0] * b[2] + a[2] * b[3],
    a[1] * b[2] + a[3] * b[3],
    a[0] * b[4] + a[2] * b[5] + a[4],
    a[1] * b[4] + a[3] * b[5] + a[5],
  ]
}
export function packVectorBytes(bytes: Uint8Array): number[] {
  const words = new Array<number>(Math.ceil(bytes.length / 4)).fill(0)
  for (let index = 0; index < bytes.length; index++) {
    const word = index >> 2
    words[word] = (words[word]! | (bytes[index]! << ((index % 4) * 8))) >>> 0
  }
  return words
}

export function validateVector(record: VectorRecord): void {
  if (!record.length) return
  const refuse = (): never => {
    throw new Error('invalid vector record')
  }
  if (record.length < 64 || record.length % 8 || record.length > 16 * 1024 * 1024)
    refuse()
  const words = vectorWords(record)
  const ordinal = (value: number | undefined, max: number) =>
    value !== undefined && Number.isInteger(value) && value >= 0 && value <= max
  const unit = (value: number | undefined) =>
    value !== undefined && value >= 0 && value <= 1
  const packed = (value: number) => ordinal(value, 0xffffffff)
  if (
    !words.every(Number.isFinite) ||
    words[0] !== 1 ||
    words[3]! < 0 ||
    words[4]! < 0 ||
    !ordinal(words[5], 9) ||
    !ordinal(words[6], 1) ||
    words[7]
  )
    refuse()
  function commands(start: number, end: number, nesting: number) {
    if (nesting > 64) refuse()
    let depth = 0,
      path = false,
      point = false,
      brush = false
    for (let at = start; at < end; ) {
      const op = words[at]!,
        count = words[at + 1]!
      if (!ordinal(op, VectorOp.radial) || op === 0 || !ordinal(count, end - at - 2))
        refuse()
      const a = words.subarray(at + 2, at + 2 + count)
      switch (op) {
        case VectorOp.save:
          if (count < 7 || !unit(a[0]) || ++depth > 256) refuse()
          if (
            count !== 7 &&
            (count < 9 ||
              !ordinal(a[7], (count - 8) * 4) ||
              a[7]! <= (count - 9) * 4 ||
              !a.subarray(8).every(packed))
          )
            refuse()
          break
        case VectorOp.restore:
          if (count || --depth < 0) refuse()
          brush = false
          break
        case VectorOp.begin:
          if (count) refuse()
          path = true
          point = false
          break
        case VectorOp.move:
          if (count !== 2 || !path) refuse()
          point = true
          break
        case VectorOp.line:
          if (count !== 2 || !point) refuse()
          break
        case VectorOp.cubic:
          if (count !== 6 || !point) refuse()
          break
        case VectorOp.quad:
          if (count !== 4 || !point) refuse()
          break
        case VectorOp.close:
          if (count || !point) refuse()
          break
        case VectorOp.solid:
          if (count !== 4 || !a.every(unit)) refuse()
          brush = true
          break
        case VectorOp.linear:
        case VectorOp.radial: {
          const radial = op === VectorOp.radial
          const first = radial ? 14 : 12
          if (
            count < first + 5 ||
            !ordinal(a[0], 1) ||
            (radial && (a[5]! < 0 || a[6]! < 0)) ||
            !ordinal(a[first - 1], (count - first) / 5) ||
            a[first - 1]! < 1 ||
            count !== first + a[first - 1]! * 5
          )
            refuse()
          for (let stop = first; stop < count; stop += 5)
            if (
              !a.subarray(stop, stop + 5).every(unit) ||
              (stop > first && a[stop]! < a[stop - 5]!)
            )
              refuse()
          brush = true
          break
        }
        case VectorOp.fill:
          if (count !== 2 || !path || !brush || !ordinal(a[0], 1) || !unit(a[1])) refuse()
          break
        case VectorOp.stroke:
          if (
            count < 6 ||
            (count - 6) % 2 ||
            !path ||
            !brush ||
            a[0]! < 0 ||
            !ordinal(a[1], 2) ||
            !ordinal(a[2], 2) ||
            a[3]! < 1 ||
            !unit(a[4]) ||
            a.subarray(6).some((n) => n < 0) ||
            (count > 6 && a.subarray(6).every((n) => n === 0))
          )
            refuse()
          break
        case VectorOp.image:
          if (
            count < 8 ||
            a[2]! <= 0 ||
            a[3]! <= 0 ||
            !ordinal(a[4], 9) ||
            !ordinal(a[5], 1) ||
            !ordinal(a[6], (count - 7) * 4) ||
            a[6]! <= (count - 8) * 4 ||
            !a.subarray(7).every(packed)
          )
            refuse()
          break
        case VectorOp.mask: {
          if (
            count < 8 ||
            !ordinal(a[0], 1) ||
            !ordinal(a[1], VectorMaskRegion.basicShape) ||
            !ordinal(a[7], count - 8)
          )
            refuse()
          const content = at + 10
          const mask = content + a[7]!
          commands(content, mask, nesting + 1)
          if (a[1] === VectorMaskRegion.basicShape) {
            const packedShape = words.subarray(mask, at + 2 + count)
            if (
              !ordinal(a[2], 65536) ||
              !a[2] ||
              a[5]! < 0 ||
              a[6]! < 0 ||
              packedShape.length !== Math.ceil(a[2]! / 4) ||
              !packedShape.every(packed)
            )
              refuse()
          } else {
            if (!ordinal(a[2], VectorMaskContent.transformedObject)) refuse()
            const matrix = a[2] === VectorMaskContent.transformedObject ? 6 : 0
            if (
              matrix &&
              (a[1] !== VectorMaskRegion.unbounded || mask + matrix > at + 2 + count)
            )
              refuse()
            commands(mask + matrix, at + 2 + count, nesting + 1)
          }
          break
        }
        case VectorOp.shader: {
          if (
            count < 7 ||
            a[2]! <= 0 ||
            a[3]! <= 0 ||
            !ordinal(a[4], 64 * 1024) ||
            !a[4] ||
            !ordinal(a[5], 128)
          )
            refuse()
          let uniform = 6 + Math.ceil(a[4]! / 4)
          if (uniform > count || !a.subarray(6, uniform).every(packed)) refuse()
          for (let i = 0; i < a[5]!; i++) {
            const nameBytes = a[uniform]!
            const values = a[uniform + 1]!
            if (!ordinal(nameBytes, 128) || !nameBytes || !ordinal(values, 64) || !values)
              refuse()
            const nameEnd = uniform + 2 + Math.ceil(nameBytes / 4)
            const next = nameEnd + values
            if (
              next > count ||
              !a.subarray(uniform + 2, nameEnd).every(packed) ||
              !a
                .subarray(nameEnd, next)
                .every((value) => Math.abs(value) <= 3.4028234663852886e38)
            )
              refuse()
            uniform = next
          }
          if (uniform !== count) refuse()
          break
        }
      }
      at += 2 + count
    }
    if (depth) refuse()
  }
  commands(8, words.length, 0)
}

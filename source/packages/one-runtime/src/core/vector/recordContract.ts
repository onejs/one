export const VectorOp = {
  save: 1,
  restore: 2,
  begin: 3,
  move: 4,
  line: 5,
  cubic: 6,
  quad: 7,
  close: 8,
  solid: 9,
  linear: 10,
  fill: 11,
  stroke: 12,
  image: 13,
  mask: 14,
  shader: 15,
  radial: 16,
} as const

export const VectorMaskRegion = {
  user: 0,
  object: 1,
  unbounded: 2,
  basicShape: 3,
} as const

export const VectorMaskContent = { user: 0, object: 1, transformedObject: 2 } as const

export type VectorRecord = Uint8Array
export type Matrix = readonly [number, number, number, number, number, number]
export const identity: Matrix = [1, 0, 0, 1, 0, 0]

export function vectorWords(record: VectorRecord): Float64Array {
  return new Float64Array(record.slice().buffer)
}

import type { Matrix, VectorRecord } from './recordContract'
export * from './recordContract'

declare global {
  function __peachValue(op: 'svgGeometry', cmd: 'multiply', a: Matrix, b: Matrix): Matrix
  function __peachValue(op: 'validVector', bytes: Uint8Array): boolean
  function __peachValue(op: 'packVector', bytes: Uint8Array): number[]
}

export function multiply(a: Matrix, b: Matrix): Matrix {
  return __peachValue('svgGeometry', 'multiply', a, b)
}

export function packVectorBytes(bytes: Uint8Array): number[] {
  return __peachValue('packVector', bytes)
}

export function validateVector(record: VectorRecord): void {
  if (!__peachValue('validVector', record)) throw new Error('invalid vector record')
}

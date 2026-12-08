const identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
const affine = [0, 1, 4, 5, 12, 13]
const cssNumber = /^[+-]?(?:\d*\.\d+|\d+)(?:e[+-]?\d+)?$/i

// computed style serializes transforms as none, matrix(), or matrix3d().
function parseMatrix(value: string): number[] {
  if (value === '' || /^none$/i.test(value.trim())) return [1, 0, 0, 1, 0, 0]
  const match = /^(matrix|matrix3d)\((.*)\)$/is.exec(value.trim())
  const terms = match?.[2]?.split(',').map((term) => term.trim()) ?? []
  if (
    terms.length !== (match?.[1]?.toLowerCase() === 'matrix' ? 6 : 16) ||
    terms.some((term) => !cssNumber.test(term) || !Number.isFinite(Number(term)))
  ) {
    throw new DOMException('Invalid transform matrix', 'SyntaxError')
  }
  return terms.map(Number)
}

export class DOMMatrixReadOnly {
  #values: Float64Array
  #is2D: boolean

  constructor(init: string | Iterable<number> = '') {
    const values = typeof init === 'string' ? parseMatrix(init) : Array.from(init, Number)
    if (values.length !== 6 && values.length !== 16)
      throw new TypeError('Expected six or sixteen matrix values')
    this.#is2D = values.length === 6
    this.#values = Float64Array.from(this.#is2D ? identity : values)
    if (this.#is2D) affine.forEach((index, i) => (this.#values[index] = values[i]!))
  }

  get m11() {
    return this.#values[0]!
  }
  get m12() {
    return this.#values[1]!
  }
  get m13() {
    return this.#values[2]!
  }
  get m14() {
    return this.#values[3]!
  }
  get m21() {
    return this.#values[4]!
  }
  get m22() {
    return this.#values[5]!
  }
  get m23() {
    return this.#values[6]!
  }
  get m24() {
    return this.#values[7]!
  }
  get m31() {
    return this.#values[8]!
  }
  get m32() {
    return this.#values[9]!
  }
  get m33() {
    return this.#values[10]!
  }
  get m34() {
    return this.#values[11]!
  }
  get m41() {
    return this.#values[12]!
  }
  get m42() {
    return this.#values[13]!
  }
  get m43() {
    return this.#values[14]!
  }
  get m44() {
    return this.#values[15]!
  }

  get a() {
    return this.m11
  }
  get b() {
    return this.m12
  }
  get c() {
    return this.m21
  }
  get d() {
    return this.m22
  }
  get e() {
    return this.m41
  }
  get f() {
    return this.m42
  }
  get is2D() {
    return this.#is2D
  }
  get isIdentity() {
    return this.#values.every((value, index) => value === identity[index])
  }

  toFloat32Array() {
    return Float32Array.from(this.#values)
  }

  toFloat64Array() {
    return this.#values.slice()
  }

  toString() {
    if (!this.#values.every(Number.isFinite))
      throw new DOMException('Matrix contains a non-finite value', 'InvalidStateError')
    return this.is2D
      ? `matrix(${affine.map((index) => this.#values[index]).join(', ')})`
      : `matrix3d(${this.#values.join(', ')})`
  }
}

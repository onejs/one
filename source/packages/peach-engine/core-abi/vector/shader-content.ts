import {
  packVectorBytes,
  validateVector,
  VectorOp,
} from '@one/runtime/core/vector/record'

export type ShaderUniforms = Record<string, number | readonly number[]>
const encoder = new TextEncoder()

export function shaderSource(source: string) {
  const bytes = encoder.encode(source)
  return { length: bytes.length, words: packVectorBytes(bytes) }
}

export function shaderContent(
  source: ReturnType<typeof shaderSource>,
  uniforms: ShaderUniforms,
  width: number,
  height: number,
): Uint8Array {
  if (width === 0 || height === 0) return new Uint8Array(0)
  const fields = Object.entries(uniforms)
  const args = [0, 0, width, height, source.length, fields.length, ...source.words]
  for (const [name, value] of fields) {
    const key = encoder.encode(name)
    const numbers = typeof value === 'number' ? [value] : value
    args.push(key.length, numbers.length, ...packVectorBytes(key), ...numbers)
  }
  const record = new Uint8Array(
    new Float64Array([1, 0, 0, 0, 0, 0, 0, 0, VectorOp.shader, args.length, ...args])
      .buffer,
  )
  validateVector(record)
  return record
}

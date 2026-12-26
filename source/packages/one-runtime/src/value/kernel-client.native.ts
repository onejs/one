import type { Kernel, KernelInstruction } from './kernelContract'
export * from './kernelContract'

declare global {
  function __peachValue(
    op: 'validKernel',
    value: unknown,
    inputs: number,
    rejectNaN: boolean,
  ): boolean
}

const numberKey = (value: number) => (Object.is(value, -0) ? '-0' : String(value))

export class KernelBuilder implements Kernel {
  readonly code: KernelInstruction[] = []
  readonly pool: number[] = []
  #interned = new Map<string, number>()
  #tables = new Map<string, number>()

  // integer operands equate signed zeros, while constants and pool entries preserve them
  instruction(op: number, a = 0, b = 0, c = 0, imm = 0) {
    const key = `${op || 0}:${a || 0}:${b || 0}:${c || 0}:${numberKey(imm)}`
    const held = this.#interned.get(key)
    if (held !== undefined) return held
    const index = this.code.length
    this.code.push([op, a, b, c, imm])
    this.#interned.set(key, index)
    return index
  }

  table(values: readonly number[]) {
    const key = values.map(numberKey).join(':')
    const held = this.#tables.get(key)
    if (held !== undefined) return held
    const offset = this.pool.length
    for (const value of values) this.pool.push(value)
    this.#tables.set(key, offset)
    return offset
  }
}

export function validKernel(kernel: Kernel, inputs = 1): boolean {
  return __peachValue('validKernel', kernel, inputs, false)
}

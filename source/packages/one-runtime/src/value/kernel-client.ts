import type { Kernel, KernelInstruction } from './kernelContract'

export * from './kernelContract'

const numberKey = (value: number) => (Object.is(value, -0) ? '-0' : String(value))

export class KernelBuilder implements Kernel {
  readonly code: KernelInstruction[] = []
  readonly pool: number[] = []
  #interned = new Map<string, number>()
  #tables = new Map<string, number>()

  // the index of the instruction, appended unless an equal one exists
  instruction(op: number, a = 0, b = 0, c = 0, imm = 0): number {
    const key = `${op}:${a}:${b}:${c}:${numberKey(imm)}`
    const held = this.#interned.get(key)
    if (held !== undefined) return held
    const index = this.code.length
    this.code.push([op, a, b, c, imm])
    this.#interned.set(key, index)
    return index
  }

  // the pool offset of `values`, shared by equal tables
  table(values: readonly number[]): number {
    const key = values.map(numberKey).join(':')
    const held = this.#tables.get(key)
    if (held !== undefined) return held
    const first = this.pool.length
    this.pool.push(...values)
    this.#tables.set(key, first)
    return first
  }
}

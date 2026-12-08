// the kernel ir native/animation/kernel.h runs: instructions in
// dependency order, each reading only earlier ones, every one's value addressable by its index,
// and the pool their tables read. the builder interns equal instructions and tables, so equal
// subexpressions share one value.
export const KERNEL_OP = {
  constant: 0,
  input: 1,
  add: 2,
  sub: 3,
  mul: 4,
  div: 5,
  min: 6,
  max: 7,
  gt: 8,
  gte: 9,
  select: 10,
  exp: 11,
  sin: 12,
  cos: 13,
  presentationSpring: 14,
  neg: 15,
  sqrt: 16,
  abs: 17,
  sampledCurve: 18,
  quotient: 19,
  pow: 20,
  cbrt: 21,
  leaf: 22,
  interpolate: 23,
  mod: 24,
  interpolateColor: 25,
  reanimatedInterpolate: 26,
  iosPixelRound: 27,
  androidEventRound: 28,
} as const

// the input slots a host fills before each run: slot 0 is the host clock in epoch ms, and the
// slots after it are the inputs the kernel's binding names, which its transport says
export const KERNEL_INPUT = { time: 0 } as const
export const KERNEL_LEAF_PARAMS = 9
export const KERNEL_LEAF_KIND = {
  spring: 0,
  timed: 1,
  linearLoop: 2,
  formSheetSettle: 3,
  stepped: 4,
  cssKeyframes: 5,
} as const
// an interpolation's extrapolation on each side (motion.h kExtend, kClamp, kIdentity), packed
// left * 4 + right
export const CSS_KEYFRAME_HEADER = 9
export const CSS_KEYFRAME_STRIDE = 6

export const KERNEL_EXTRAPOLATION = { extend: 0, clamp: 1, identity: 2 } as const
export const KERNEL_EXTEND_BOTH = 0
export const KERNEL_CLAMP_BOTH = 1 * 4 + 1

export type KernelInstruction = readonly [
  op: number,
  a: number,
  b: number,
  c: number,
  imm: number,
]

export interface Kernel {
  readonly code: readonly KernelInstruction[]
  readonly pool: readonly number[]
}

// kernel.h's encoded form: the instruction count, the pool count, five words an instruction,
// then the pool
export function encodeKernel(kernel: Kernel): number[] {
  const words = [kernel.code.length, kernel.pool.length]
  for (const instruction of kernel.code) words.push(...instruction)
  for (const n of kernel.pool) words.push(n)
  return words
}

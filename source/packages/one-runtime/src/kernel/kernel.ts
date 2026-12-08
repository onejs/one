import {
  KERNEL_EXTRAPOLATION,
  CSS_KEYFRAME_HEADER,
  CSS_KEYFRAME_STRIDE,
  KERNEL_LEAF_KIND,
  KERNEL_LEAF_PARAMS,
  KERNEL_OP,
  type Kernel,
} from '../value/kernelContract'

export * from '../value/kernel-client.ts'

export function validKernel(kernel: Kernel, inputs = 1): boolean {
  const { code, pool } = kernel
  const table = (first: number, count: number) =>
    count >= 1 && first >= 0 && first + count <= pool.length
  const input = (slot: number) => slot >= 0 && slot < inputs
  return code.every(([op, a, b, c, imm], index) => {
    const before = (at: number) => at >= 0 && at < index
    if (![op, a, b, c].every((word) => (word | 0) === word)) return false
    switch (op) {
      case KERNEL_OP.constant:
        return true
      case KERNEL_OP.input:
        return input(a)
      case KERNEL_OP.add:
      case KERNEL_OP.sub:
      case KERNEL_OP.mul:
      case KERNEL_OP.div:
      case KERNEL_OP.min:
      case KERNEL_OP.max:
      case KERNEL_OP.gt:
      case KERNEL_OP.gte:
      case KERNEL_OP.quotient:
      case KERNEL_OP.pow:
        return before(a) && before(b)
      case KERNEL_OP.select:
      case KERNEL_OP.presentationSpring:
        return before(a) && before(b) && before(c)
      case KERNEL_OP.exp:
      case KERNEL_OP.sin:
      case KERNEL_OP.cos:
      case KERNEL_OP.neg:
      case KERNEL_OP.sqrt:
      case KERNEL_OP.abs:
      case KERNEL_OP.cbrt:
      case KERNEL_OP.mod:
        return before(a)
      case KERNEL_OP.sampledCurve:
        return before(a) && table(b, c) && imm > 0
      case KERNEL_OP.leaf: {
        if (
          a < KERNEL_LEAF_KIND.spring ||
          a > KERNEL_LEAF_KIND.cssKeyframes ||
          !table(b, KERNEL_LEAF_PARAMS) ||
          !input(c)
        )
          return false
        if (a === KERNEL_LEAF_KIND.cssKeyframes) {
          const count = kernel.pool[b + 7]!
          return (
            Number.isInteger(count) &&
            count >= 2 &&
            table(b, CSS_KEYFRAME_HEADER + CSS_KEYFRAME_STRIDE * count) &&
            validCSSKeyframes(kernel.pool, b, count)
          )
        }
        if (a !== KERNEL_LEAF_KIND.stepped) return true
        const duration = kernel.pool[b + 3]!
        const intervals = kernel.pool[b + 4]!
        const first = kernel.pool[b + 5]!
        const jumps = kernel.pool[b + 6]!
        return (
          duration >= 0 &&
          Number.isInteger(intervals) &&
          intervals >= 1 &&
          intervals <= 0x7fffffff &&
          (first === 0 || first === 1) &&
          jumps > 0 &&
          (jumps === intervals || jumps === intervals + (first === 1 ? 1 : -1))
        )
      }
      case KERNEL_OP.interpolate:
      case KERNEL_OP.reanimatedInterpolate:
        return (
          before(a) &&
          c >= (op === KERNEL_OP.interpolate ? 1 : 2) &&
          table(b, 2 * c) &&
          Number.isInteger(imm) &&
          imm >= 0 &&
          imm < 12 &&
          imm % 4 <= KERNEL_EXTRAPOLATION.identity
        )
      case KERNEL_OP.iosPixelRound:
        return before(a) && imm >= 1 && imm <= 4
      case KERNEL_OP.androidEventRound:
        return before(a) && imm > 0 && imm <= 5
      case KERNEL_OP.interpolateColor:
        return before(a) && c >= 1 && table(b, 5 * c)
      default:
        return false
    }
  })
}

function validCSSKeyframes(pool: readonly number[], at: number, count: number) {
  const duration = pool[at + 1]!,
    iterations = pool[at + 2]!
  const direction = pool[at + 3]!,
    fill = pool[at + 4]!,
    paused = pool[at + 8]!
  if (
    duration < 0 ||
    (iterations !== -1 && iterations < 0) ||
    !Number.isInteger(direction) ||
    direction < 0 ||
    direction > 3 ||
    !Number.isInteger(fill) ||
    fill < 0 ||
    fill > 3 ||
    (paused !== 0 && paused !== 1)
  )
    return false
  let offset = -1
  for (let i = 0; i < count; i++) {
    const stop = at + CSS_KEYFRAME_HEADER + i * CSS_KEYFRAME_STRIDE
    const next = pool[stop]!
    const x1 = pool[stop + 2]!,
      y1 = pool[stop + 3]!
    const x2 = pool[stop + 4]!,
      y2 = pool[stop + 5]!
    if (
      next <= offset ||
      next > 1 ||
      (i === 0 && next !== 0) ||
      (i === count - 1 && next !== 1)
    )
      return false
    if (x1 === -1) {
      if (
        !Number.isInteger(y1) ||
        y1 < 1 ||
        y1 > 0x7fffffff ||
        (x2 !== 0 && x2 !== 1) ||
        y2 <= 0 ||
        (y2 !== y1 && y2 !== y1 + (x2 === 1 ? 1 : -1))
      )
        return false
    } else if (x1 < 0 || x1 > 1 || x2 < 0 || x2 > 1) return false
    offset = next
  }
  return true
}

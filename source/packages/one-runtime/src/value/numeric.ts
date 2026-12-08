import { exprValue, type BinaryNumericOp, type NumericInput, type Value } from './client'
import { KERNEL_OP } from './kernel-client'

function checkFinite(input: NumericInput) {
  if (typeof input === 'number' && !Number.isFinite(input))
    throw new Error('invalid kernel source')
}

function binary(op: BinaryNumericOp) {
  return (left: NumericInput, right: NumericInput): Value<number> => {
    checkFinite(left)
    checkFinite(right)
    return exprValue({ op, a: left, b: right })
  }
}

export const add = binary(KERNEL_OP.add)
export const subtract = binary(KERNEL_OP.sub)
export const multiply = binary(KERNEL_OP.mul)
export const divide = binary(KERNEL_OP.div)
export const min = binary(KERNEL_OP.min)
export const max = binary(KERNEL_OP.max)
export const greaterThan = binary(KERNEL_OP.gt)
export const atLeast = binary(KERNEL_OP.gte)
export const abs = (input: NumericInput): Value<number> => {
  checkFinite(input)
  return exprValue({ op: KERNEL_OP.abs, a: input })
}
export const exp = (input: NumericInput): Value<number> => {
  checkFinite(input)
  return exprValue({ op: KERNEL_OP.exp, a: input })
}
export const clamp = (
  input: NumericInput,
  lower: NumericInput,
  upper: NumericInput,
): Value<number> => min(max(input, lower), upper)

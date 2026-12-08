import { encodeKernel, type Kernel } from './kernel-client'

declare global {
  function __peachValue(op: 'validKernel', words: Float64Array, inputs: number): boolean
}

export function validKernel(kernel: Kernel, inputs: number): boolean {
  return __peachValue('validKernel', new Float64Array(encodeKernel(kernel)), inputs)
}

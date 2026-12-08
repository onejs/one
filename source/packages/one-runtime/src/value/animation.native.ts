import { encodeKernel } from './kernel-client'
import type { SpringLeaf } from './animationContract'
import type { Kernel } from './kernelContract'
import type { SpringInput } from './springContract'

declare global {
  function __peachValue(
    op: 'springLeaf',
    from: number,
    to: number,
    config: SpringInput,
    anchor: number,
    fixedDuration: number | undefined,
  ): SpringLeaf | null
  function __peachValue(
    op: 'sampleKernel',
    words: Float64Array,
    inputs: Float64Array,
  ): number[]
}

export function springLeaf(
  from: number,
  to: number,
  config: SpringInput,
  anchor: number,
  fixedDuration?: number,
): SpringLeaf | null {
  return __peachValue('springLeaf', from, to, config, anchor, fixedDuration)
}

export function sampleKernel(kernel: Kernel, inputs: readonly number[]): number[] {
  return __peachValue(
    'sampleKernel',
    new Float64Array(encodeKernel(kernel)),
    new Float64Array(inputs),
  )
}

export { springLeaf as valueSpringLeaf }

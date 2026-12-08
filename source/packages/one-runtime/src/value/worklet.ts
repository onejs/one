import type { WorkletKernel, WorkletKernelClosure } from '../kernel/worklet-kernel'
import type { PeachCore } from '../web/coreContract'
import type { KernelBuilder } from './kernel-client'

export type WorkletLowerer = (
  recipe: WorkletKernel,
  closure: WorkletKernelClosure,
  builder: KernelBuilder,
) => number[] | undefined

const lowerers = new WeakMap<PeachCore, WorkletLowerer>()
export function attachWorkletLowerer<T extends PeachCore>(
  core: T,
  lower: WorkletLowerer,
): T {
  lowerers.set(core, lower)
  return core
}
export function lowerWorkletKernel(core: PeachCore, ...args: Parameters<WorkletLowerer>) {
  const lower = lowerers.get(core)
  if (!lower) throw new Error('this core has no native worklet compiler')
  return lower(...args)
}

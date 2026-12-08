import { timelinePool } from '../../../one-v3/src/platform/web/valueMath'
import { KERNEL_LEAF_KIND, KERNEL_OP } from './kernelContract'
import type { TimelineSource } from '../../../one-v3/src/platform/valueContract'
import type { Kernel } from './kernelContract'
export type { Keyframe, TimelineSource } from '../../../one-v3/src/platform/valueContract'

export function resolveTimeline(
  source: TimelineSource,
  clock: number,
): { kernel: Kernel; outputs: number; settle?: { at: number; to: number } } {
  return {
    kernel: {
      code: [[KERNEL_OP.leaf, KERNEL_LEAF_KIND.cssKeyframes, 0, 0, 0]],
      pool: timelinePool(source, clock),
    },
    outputs: 0,
    settle: Number.isFinite(source.iterations)
      ? { at: clock + source.duration * source.iterations, to: source.to }
      : undefined,
  }
}

import { KERNEL_OP, type Kernel } from './kernelContract'
import type {
  DecayConfig,
  SpringConfig,
  TimingConfig,
} from '../../../one-v3/src/platform/valueContract'
import type { Value } from './client'
import type { TimelineSource } from './timeline'
export type {
  DecayConfig,
  InterpolationOptions,
  RGBA,
  SpringConfig,
  TimingConfig,
} from '../../../one-v3/src/platform/valueContract'

export type KernelOutputs = number | readonly [number, number, number, number]
export type KernelSource = {
  kernel: Kernel
  outputs: KernelOutputs
  inputs?: readonly Value<number>[]
  settle?: { at: number; to: number }
}
export type MotionSource =
  | KernelSource
  | TimelineSource
  | { kind: 'timing'; to: number; config: TimingConfig }
  | { kind: 'spring'; to: number; config: SpringConfig }
  | { kind: 'decay'; velocity: number; config: DecayConfig }
export const MotionProperty = {
  translateX: 1,
  translateY: 2,
  translateZ: 3,
  scaleX: 4,
  scaleY: 5,
  scaleZ: 6,
  rotateX: 7,
  rotateY: 8,
  rotateZ: 9,
  opacity: 10,
  backgroundColor: 11,
  borderColor: 12,
  shadowColor: 13,
  layoutX: 14,
  layoutY: 15,
  layoutWidth: 16,
  layoutHeight: 17,
} as const
export type MotionProperty = (typeof MotionProperty)[keyof typeof MotionProperty]
export function linkedSource(input: Value<number>): KernelSource {
  return {
    kernel: { code: [[KERNEL_OP.input, 1, 0, 0, 0]], pool: [] },
    outputs: 0,
    inputs: [input],
  }
}
export function timing(
  to: number,
  config: TimingConfig = { duration: 300 },
): Extract<MotionSource, { kind: 'timing' }> {
  return { kind: 'timing', to, config }
}
export function spring(
  to: number,
  config: SpringConfig = { stiffness: 100, damping: 10, mass: 1 },
): Extract<MotionSource, { kind: 'spring' }> {
  return { kind: 'spring', to, config }
}
export function decay(
  velocity: number,
  config: DecayConfig = {},
): Extract<MotionSource, { kind: 'decay' }> {
  return { kind: 'decay', velocity, config }
}

import { runKernel, springRestMs } from '../kernel/run-kernel'
import type { SpringLeaf } from './animationContract'
import type { Kernel } from './kernelContract'
import type { SpringConfig } from './motion'

export function valueSpringLeaf(
  from: number,
  to: number,
  config: Omit<SpringConfig, 'restMs'> & {
    restDisplacementThreshold: number
    restSpeedThreshold: number
  },
  anchor: number,
  restMs?: number,
): SpringLeaf | null {
  const {
    stiffness,
    damping,
    mass,
    velocity = 0,
    restDisplacementThreshold,
    restSpeedThreshold,
  } = config
  if (
    damping === 0 ||
    !Number.isFinite(from) ||
    !Number.isFinite(to) ||
    (restMs !== undefined && !Number.isFinite(restMs))
  )
    return null
  const duration =
    from === to && velocity === 0
      ? 0
      : (restMs ??
        springRestMs(from, to, {
          stiffness,
          damping,
          mass,
          initialVelocity: velocity,
          restDisplacementThreshold,
          restSpeedThreshold,
        }))
  return duration === null
    ? null
    : [anchor, from, to, stiffness, damping, mass, velocity, duration, 0]
}

export function sampleKernel(kernel: Kernel, inputs: readonly number[]): number[] {
  const values: number[] = []
  runKernel(kernel, inputs, values)
  return values
}

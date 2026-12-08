import {
  resolveDecay,
  type ResolvedBrowserSpring,
} from '../../../one-v3/src/platform/web/valueMath'
import { KernelBuilder, KERNEL_LEAF_KIND, KERNEL_OP } from './kernel-client'
import type { DecayConfig } from '../../../one-v3/src/platform/valueContract'
import type { Kernel } from './kernelContract'

function springLeaf(
  builder: KernelBuilder,
  spring: ResolvedBrowserSpring,
  anchorClock: number,
): number {
  const pool = builder.table([
    anchorClock,
    spring.from,
    spring.to,
    spring.stiffness,
    spring.damping,
    spring.mass,
    spring.velocity,
    spring.durationMs,
    0,
  ])
  return builder.instruction(KERNEL_OP.leaf, KERNEL_LEAF_KIND.spring, pool, 0)
}

function buildExponentialCurve(
  builder: KernelBuilder,
  clock: number,
  from: number,
  distanceScale: number,
  rate: number,
  maxElapsedMs: number,
  clamp?: readonly [number, number],
): number {
  const time = builder.instruction(KERNEL_OP.input, 0)
  const startClock = builder.instruction(KERNEL_OP.constant, 0, 0, 0, clock)
  const zero = builder.instruction(KERNEL_OP.constant, 0, 0, 0, 0)
  const maxT = builder.instruction(KERNEL_OP.constant, 0, 0, 0, maxElapsedMs)
  const rawElapsed = builder.instruction(KERNEL_OP.sub, time, startClock)
  const nonNeg = builder.instruction(KERNEL_OP.max, rawElapsed, zero)
  const elapsed = builder.instruction(KERNEL_OP.min, nonNeg, maxT)
  const negRate = builder.instruction(KERNEL_OP.constant, 0, 0, 0, -rate)
  const exponent = builder.instruction(KERNEL_OP.mul, negRate, elapsed)
  const factor = builder.instruction(KERNEL_OP.exp, exponent)
  const one = builder.instruction(KERNEL_OP.constant, 0, 0, 0, 1)
  const progress = builder.instruction(KERNEL_OP.sub, one, factor)
  const scale = builder.instruction(KERNEL_OP.constant, 0, 0, 0, distanceScale)
  const delta = builder.instruction(KERNEL_OP.mul, scale, progress)
  const origin = builder.instruction(KERNEL_OP.constant, 0, 0, 0, from)
  let output = builder.instruction(KERNEL_OP.add, origin, delta)
  if (clamp) {
    const low = builder.instruction(KERNEL_OP.constant, 0, 0, 0, clamp[0])
    const high = builder.instruction(KERNEL_OP.constant, 0, 0, 0, clamp[1])
    output = builder.instruction(KERNEL_OP.max, output, low)
    output = builder.instruction(KERNEL_OP.min, output, high)
  }
  return output
}

export function resolveDecayKernel(
  from: number,
  velocity: number,
  config: DecayConfig,
  clock: number,
): { kernel: Kernel; outputs: number; settle: { at: number; to: number } } {
  const resolved = resolveDecay(from, velocity, config)
  const builder = new KernelBuilder()

  if (resolved.mode === 'rest') {
    const output = builder.instruction(KERNEL_OP.constant, 0, 0, 0, resolved.to)
    return { kernel: builder, outputs: output, settle: { at: clock, to: resolved.to } }
  }

  if (resolved.mode === 'spring') {
    const output = springLeaf(builder, resolved.spring, clock)
    return {
      kernel: builder,
      outputs: output,
      settle: { at: clock + resolved.durationMs, to: resolved.to },
    }
  }

  if (resolved.mode === 'free') {
    const output = buildExponentialCurve(
      builder,
      clock,
      resolved.from,
      resolved.distanceScale,
      resolved.rate,
      resolved.durationMs,
      resolved.clamp,
    )
    return {
      kernel: builder,
      outputs: output,
      settle: { at: clock + resolved.durationMs, to: resolved.to },
    }
  }

  // two-phase rubber band: free exponential decay until hitClock, then native bounce spring
  const hitClock = clock + resolved.hitMs
  const time = builder.instruction(KERNEL_OP.input, 0)
  const hitConst = builder.instruction(KERNEL_OP.constant, 0, 0, 0, hitClock)
  const beforeHit = builder.instruction(KERNEL_OP.gt, hitConst, time)
  const decayVal = buildExponentialCurve(
    builder,
    clock,
    resolved.from,
    resolved.distanceScale,
    resolved.rate,
    resolved.hitMs,
  )
  const bounceVal = springLeaf(builder, resolved.bounce, hitClock)
  const output = builder.instruction(KERNEL_OP.select, beforeHit, decayVal, bounceVal)
  return {
    kernel: builder,
    outputs: output,
    settle: { at: clock + resolved.durationMs, to: resolved.to },
  }
}

import { sampleKernel, valueSpringLeaf } from './animation'
import { resolveDecayKernel } from './decay'
import { KernelBuilder, KERNEL_LEAF_KIND, KERNEL_OP } from './kernel-client'
import { validKernel } from './kernel-validation'
import { resolveTimeline } from './timeline'
import type { Value } from './client'
import type { InterpolationOptions, KernelSource, MotionSource } from './motionContract'
export * from './motionContract'

export function resolveSource(
  source: MotionSource,
  from: number,
  clock: number,
): KernelSource {
  if ('kernel' in source) return source
  if (source.kind === 'timeline') return resolveTimeline(source, clock)
  if (source.kind === 'decay')
    return resolveDecayKernel(from, source.velocity, source.config, clock)
  const builder = new KernelBuilder()
  let params: readonly number[], kind: number
  if (source.kind === 'timing') {
    if (source.config.duration < 0) throw new Error('timing duration must be nonnegative')
    params = [
      clock,
      from,
      source.to,
      source.config.duration,
      ...(source.config.easing ?? [0, 0, 1, 1]),
      0,
    ]
    kind = KERNEL_LEAF_KIND.timed
  } else {
    const { stiffness, damping, mass, velocity = 0, restMs } = source.config
    if (
      ![stiffness, damping, mass, velocity].every(Number.isFinite) ||
      stiffness <= 0 ||
      damping < 0 ||
      mass <= 0 ||
      (restMs !== undefined && restMs < 0)
    )
      throw new Error('invalid spring parameters')
    // rest is the point the spring can no longer move a thousandth of its travel, in any unit.
    const omega = Math.sqrt(stiffness / mass)
    const rest = 0.001 * Math.max(Math.abs(source.to - from), Math.abs(velocity) / omega)
    const leaf = valueSpringLeaf(
      from,
      source.to,
      {
        stiffness,
        damping,
        mass,
        velocity,
        restDisplacementThreshold: rest,
        restSpeedThreshold: rest * omega,
      },
      clock,
      restMs,
    )
    if (!leaf) throw new Error('spring must settle within thirty seconds')
    params = leaf
    kind = KERNEL_LEAF_KIND.spring
  }
  const output = builder.instruction(KERNEL_OP.leaf, kind, builder.table(params), 0)
  const duration = source.kind === 'timing' ? source.config.duration : params[7]!
  return {
    kernel: builder,
    outputs: output,
    settle: { at: clock + duration, to: source.to },
  }
}
const preparedSource = Symbol('preparedSource')
export type PreparedSource = {
  readonly [preparedSource]: true
  readonly source: KernelSource
  readonly inputs: KernelSource['inputs']
}

export function kernelRecord(
  prepared: PreparedSource,
  inputs: readonly bigint[],
  clock: number,
): Uint8Array {
  const { source } = prepared
  const outputCount = typeof source.outputs === 'number' ? 1 : source.outputs.length
  const { code, pool } = source.kernel
  const bytes = new Uint8Array(
    40 + code.length * 24 + pool.length * 8 + inputs.length * 8,
  )
  const view = new DataView(bytes.buffer)
  view.setFloat64(0, clock, true)
  view.setUint32(8, code.length, true)
  view.setUint32(12, pool.length, true)
  view.setUint32(16, outputCount, true)
  view.setUint32(20, inputs.length, true)
  if (typeof source.outputs === 'number') {
    view.setUint32(24, source.outputs, true)
  } else {
    for (let i = 0; i < outputCount; i++)
      view.setUint32(24 + i * 4, source.outputs[i]!, true)
  }
  let at = 40
  for (let i = 0; i < code.length; i++) {
    const instruction = code[i]!
    view.setInt32(at, instruction[0], true)
    view.setInt32(at + 4, instruction[1], true)
    view.setInt32(at + 8, instruction[2], true)
    view.setInt32(at + 12, instruction[3], true)
    view.setFloat64(at + 16, instruction[4], true)
    at += 24
  }
  for (let i = 0; i < pool.length; i++) {
    view.setFloat64(at, pool[i]!, true)
    at += 8
  }
  for (let i = 0; i < inputs.length; i++) {
    view.setBigUint64(at, inputs[i]!, true)
    at += 8
  }
  return bytes
}
export function interpolationSource(
  input: Value<number>,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options: InterpolationOptions = {},
): KernelSource {
  if (
    inputRange.length < 2 ||
    inputRange.length !== outputRange.length ||
    inputRange.some((n, i) => !Number.isFinite(n) || (i > 0 && n <= inputRange[i - 1]!))
  )
    throw new Error(
      'interpolation ranges must have matching lengths and increasing inputs',
    )
  const sides = { extend: 0, clamp: 1, identity: 2 }
  const builder = new KernelBuilder(),
    source = builder.instruction(KERNEL_OP.input, 1)
  const output = builder.instruction(
    KERNEL_OP.interpolate,
    source,
    builder.table([...inputRange, ...outputRange]),
    inputRange.length,
    sides[options.left ?? 'extend'] * 4 + sides[options.right ?? 'extend'],
  )
  return { kernel: builder, outputs: output, inputs: [input] }
}

export function prepareSource(source: KernelSource): PreparedSource {
  const outputs = typeof source.outputs === 'number' ? [source.outputs] : source.outputs
  if (
    !source.kernel.code.length ||
    !validKernel(source.kernel, 1 + (source.inputs?.length ?? 0)) ||
    !source.kernel.pool.every(Number.isFinite) ||
    !source.kernel.code.every((instruction) => Number.isFinite(instruction[4])) ||
    outputs.some(
      (output) =>
        !Number.isInteger(output) || output < 0 || output >= source.kernel.code.length,
    )
  )
    throw new Error('invalid kernel source')
  return { [preparedSource]: true, source, inputs: source.inputs }
}
export function rebindSource(
  prepared: PreparedSource,
  inputs: readonly Value<number>[],
): PreparedSource {
  return { [preparedSource]: true, source: { ...prepared.source, inputs }, inputs }
}
export function sampleSource(
  prepared: PreparedSource,
  clock: number,
): readonly [number, number, number, number] {
  const { source } = prepared
  const values = sampleKernel(source.kernel, [
    clock,
    ...(source.inputs ?? []).map((input) => input.get()),
  ])
  const outputs = typeof source.outputs === 'number' ? [source.outputs] : source.outputs
  const result: [number, number, number, number] = [0, 0, 0, 0]
  outputs.forEach((output, channel) => {
    result[channel] = values[output]!
  })
  if (!result.every(Number.isFinite)) throw new Error('nonfinite kernel source output')
  return result
}

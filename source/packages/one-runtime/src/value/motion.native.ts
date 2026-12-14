import { resolveDecayKernel } from './decay'
import { resolveTimeline, type TimelineSource } from './timeline'
import type { Value } from './client'
import type {
  InterpolationOptions,
  KernelSource,
  MotionSource,
  RGBA,
} from './motionContract'
export * from './motionContract'

declare const motionHandle: unique symbol
type MotionHandle = { readonly [motionHandle]: true }
export type PreparedSource = { handle: MotionHandle; inputs: KernelSource['inputs'] }
const noInputHandles = new Uint8Array()

declare global {
  function __peachValue(
    op: 'resolveMotion',
    source: Exclude<
      MotionSource,
      KernelSource | TimelineSource | Extract<MotionSource, { kind: 'decay' }>
    >,
    from: number,
    clock: number,
  ): KernelSource
  function __peachValue(
    op: 'interpolateMotion',
    inputs: readonly number[],
    outputs: readonly number[],
    options?: InterpolationOptions,
  ): KernelSource
  function __peachValue(
    op: 'prepareMotion',
    source: KernelSource,
    inputCount: number,
  ): MotionHandle
  function __peachValue(
    op: 'sampleMotion',
    source: MotionHandle,
    inputs: readonly number[] | undefined,
    clock: number,
  ): RGBA
  function __peachValue(
    op: 'motionRecord',
    source: MotionHandle,
    inputs: Uint8Array,
    clock: number,
  ): Uint8Array
}

export function resolveSource(
  source: MotionSource,
  from: number,
  clock: number,
): KernelSource {
  if ('kernel' in source) return source
  if (source.kind === 'timeline') return resolveTimeline(source, clock)
  if (source.kind === 'decay')
    return resolveDecayKernel(from, source.velocity, source.config, clock)
  return __peachValue('resolveMotion', source, from, clock)
}

export function interpolationSource(
  input: Value<number>,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options?: InterpolationOptions,
): KernelSource {
  return {
    ...__peachValue('interpolateMotion', inputRange, outputRange, options),
    inputs: [input],
  }
}

export function prepareSource(source: KernelSource): PreparedSource {
  const inputs = source.inputs?.slice()
  return { handle: __peachValue('prepareMotion', source, inputs?.length ?? 0), inputs }
}
export function rebindSource(
  prepared: PreparedSource,
  inputs: readonly Value<number>[],
): PreparedSource {
  return { handle: prepared.handle, inputs }
}

export function sampleSource(source: PreparedSource, clock: number): RGBA {
  return __peachValue(
    'sampleMotion',
    source.handle,
    source.inputs?.map((input) => input.get()),
    clock,
  )
}

export function kernelRecord(
  source: PreparedSource,
  inputs: readonly bigint[],
  clock: number,
): Uint8Array {
  return __peachValue(
    'motionRecord',
    source.handle,
    inputs.length ? new Uint8Array(BigUint64Array.from(inputs).buffer) : noInputHandles,
    clock,
  )
}

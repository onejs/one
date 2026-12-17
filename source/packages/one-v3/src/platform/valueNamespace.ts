import {
  batchValues,
  derive,
  interpolate,
  isValue,
  value,
  requireNativeValue,
} from '@one/runtime/value/client'
export { isValue }
// oxlint-disable-next-line no-restricted-imports -- the bundler picks this module's platform file from the relative path
import { decay, spring, timing } from '@one/runtime/value/motion'
import {
  abs,
  add,
  atLeast,
  clamp,
  divide,
  exp,
  greaterThan,
  max,
  min,
  multiply,
  subtract,
} from '@one/runtime/value/numeric'
import { morphPath } from '@one/runtime/vector/morph-path'
import { timeline } from './web/valueMath'
export {
  useCurrent,
  useDerive,
  useDeriveFields,
  useInterpolate,
  useValue,
} from './valueHooks'
import type { MotionStyle, Value } from './valueContract'

export type {
  DecayConfig,
  MotionStyle,
  RGBA,
  SpringConfig,
  TimingConfig,
  Value,
} from './valueContract'

function nativeInput(input: number | Value<number>) {
  return typeof input === 'number' ? input : requireNativeValue(input)
}

declare module 'react' {
  interface HTMLAttributes<T> {
    motion?: MotionStyle | undefined
  }
  interface SVGAttributes<T> {
    motion?: MotionStyle | undefined
  }
}

export const Values: typeof import('./values.web').Values = Object.freeze<
  typeof import('./values.web').Values
>({
  value,
  derive,
  interpolate: (input, inputRange, outputRange, options) =>
    interpolate(requireNativeValue(input), inputRange, outputRange, options),
  add: (a, b) => add(nativeInput(a), nativeInput(b)),
  subtract: (a, b) => subtract(nativeInput(a), nativeInput(b)),
  multiply: (a, b) => multiply(nativeInput(a), nativeInput(b)),
  divide: (a, b) => divide(nativeInput(a), nativeInput(b)),
  min: (a, b) => min(nativeInput(a), nativeInput(b)),
  max: (a, b) => max(nativeInput(a), nativeInput(b)),
  clamp: (input, lower, upper) =>
    clamp(nativeInput(input), nativeInput(lower), nativeInput(upper)),
  exp: (input) => exp(nativeInput(input)),
  abs: (input) => abs(nativeInput(input)),
  greaterThan: (a, b) => greaterThan(nativeInput(a), nativeInput(b)),
  atLeast: (a, b) => atLeast(nativeInput(a), nativeInput(b)),
  // value.setSource(spring(to)) and value.setSource(timing(to)) animate on the compositor
  // and resolve true once they rest, false when something replaces them first
  spring,
  timing,
  decay,
  timeline,
  morphPath,
  batch: batchValues,
})

export { useKeyboardValues } from './keyboardValues.native'
export { useScrollOffset } from './scrollOffset.native'

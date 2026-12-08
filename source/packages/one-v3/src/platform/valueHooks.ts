import {
  derive,
  interpolate,
  requireNativeValue,
  value,
  type Value,
} from '@one/runtime/value/client'
import { useState } from 'react'
import { derivedValueHooks } from './valueDerivedHooks'

export function useValue<T>(initial: T): Value<T> {
  return useState(() => value(initial))[0]
}

export { useCurrent } from './valueCurrent'

export const { useDerive, useDeriveFields, useInterpolate } = derivedValueHooks(
  derive,
  (input, inputRange, outputRange, options) =>
    interpolate(requireNativeValue(input), inputRange, outputRange, options),
)

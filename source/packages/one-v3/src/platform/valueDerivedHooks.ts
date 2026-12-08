import { useMemo, useState, type DependencyList } from 'react'
import type { InterpolationOptions, Value } from './valueContract'

type Derive = <T>(compute: () => T) => Value<T>
type Interpolate = (
  input: Value<number>,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options?: InterpolationOptions,
) => Value<number>

const sameDeps = (a: DependencyList, b: DependencyList) =>
  a.length === b.length && a.every((dep, index) => Object.is(dep, b[index]))

// react compiler only takes a literal deps list for useMemo, so the caller's
// last deps live in state and a change replaces them during render.
function useDepsMemo<T>(create: () => T, deps: DependencyList): T {
  const [memo, setMemo] = useState(() => ({ deps, value: create() }))
  if (sameDeps(memo.deps, deps)) return memo.value
  const next = { deps, value: create() }
  setMemo(next)
  return next.value
}

// a binding follows its value's identity, so a value made during render
// re-attaches every bound style on every render. these keep it across renders.
export function derivedValueHooks(derive: Derive, interpolate: Interpolate) {
  function useDerive<T>(compute: () => T, deps: DependencyList): Value<T> {
    return useDepsMemo(() => derive(compute), deps)
  }

  function useDeriveFields<T extends Record<string, number>>(
    compute: () => T,
    deps: DependencyList,
  ): { readonly [K in keyof T]: Value<number> }
  function useDeriveFields(
    compute: () => Record<string, number>,
    deps: DependencyList,
  ): Readonly<Record<string, Value<number>>> {
    return useDepsMemo(() => {
      const source = derive(compute)
      const fields: Record<string, Value<number>> = {}
      for (const key of Object.keys(source.get()))
        fields[key] = derive(() => source.get()[key] ?? 0)
      return fields
    }, deps)
  }

  // ranges compare by content, so inline array literals keep the value
  function useInterpolate(
    input: Value<number>,
    inputRange: readonly number[],
    outputRange: readonly number[],
    options?: InterpolationOptions,
  ): Value<number> {
    const left = options?.left
    const right = options?.right
    const inputKey = inputRange.join()
    const outputKey = outputRange.join()
    return useMemo(
      () =>
        interpolate(
          input,
          inputKey.split(',').map(Number),
          outputKey.split(',').map(Number),
          {
            left,
            right,
          },
        ),
      [input, inputKey, outputKey, left, right],
    )
  }

  return { useDerive, useDeriveFields, useInterpolate }
}

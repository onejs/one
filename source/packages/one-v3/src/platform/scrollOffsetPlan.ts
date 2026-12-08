import { useCallback } from 'react'
import type { Value } from './valueContract'

export type ScrollOffsetOutputs = {
  readonly x?: Value<number>
  readonly y?: Value<number>
}

export type ScrollOffsetTarget = Value<number> | ScrollOffsetOutputs

function isValueTarget(target: ScrollOffsetTarget): target is Value<number> {
  return 'get' in target && typeof target.get === 'function'
}

export function resolveScrollOffset(
  target: ScrollOffsetTarget | undefined,
  axis: 'x' | 'y' = 'y',
): ScrollOffsetOutputs | undefined {
  if (!target) return undefined
  if (isValueTarget(target)) return axis === 'x' ? { x: target } : { y: target }
  return target.x || target.y ? target : undefined
}

export function useScrollOffsetMount(
  target: ScrollOffsetTarget | undefined,
  mount: (node: unknown, outputs: ScrollOffsetOutputs) => () => void,
) {
  const resolved = resolveScrollOffset(target)
  const x = resolved?.x
  const y = resolved?.y
  return useCallback(
    (node: unknown) => {
      if (node === null || (!x && !y)) return
      return mount(node, { x, y })
    },
    [mount, x, y],
  )
}

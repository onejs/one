import { useSyncExternalStore } from 'react'
import type { Value } from './valueContract'

export function useCurrent<T>(source: Value<T>): T {
  return useSyncExternalStore(source.subscribe, source.snapshot, source.snapshot)
}

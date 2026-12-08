import { useEffect, useMemo } from 'react'
import type { Value } from './client'

export interface SharedValue<T> {
  value: T
  get(): T
  set(next: T | ((current: T) => T)): void
  modify(modifier?: (current: T) => T, forceUpdate?: boolean): void
  addListener(id: number, listener: (current: T) => void): void
  removeListener(id: number): void
}
export type DerivedValue<T> = Readonly<SharedValue<T>>
export const sharedSources = new WeakMap<object, Value<unknown>>()

class SharedSource<T> implements SharedValue<T> {
  readonly listeners = new Map<number, () => void>()
  constructor(readonly source: Value<T>) {
    sharedSources.set(this, source)
  }
  get value(): T {
    return this.source.get()
  }
  get(): T {
    return this.source.get()
  }
  set(): never {
    throw new Error('derived values are read-only')
  }
  modify(): never {
    throw new Error('derived values are read-only')
  }
  addListener(id: number, listener: (current: T) => void): void {
    this.removeListener(id)
    this.listeners.set(
      id,
      this.source.subscribe(() => listener(this.source.get())),
    )
  }
  removeListener(id: number): void {
    this.listeners.get(id)?.()
    this.listeners.delete(id)
  }
}
export function useSharedSource<T>(source: Value<T>): DerivedValue<T> {
  const held = useMemo(() => new SharedSource(source), [source])
  useEffect(
    () => () => {
      for (const unsubscribe of held.listeners.values()) unsubscribe()
      held.listeners.clear()
    },
    [held],
  )
  return held
}

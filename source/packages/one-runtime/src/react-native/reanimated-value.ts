import { value, type Value } from '@one/runtime/value/client'
import { sharedSources, type SharedValue } from '@one/runtime/value/reanimated-source'
import { useEffect, useState } from 'react'
import {
  animationDefinition,
  compileAnimation,
  sampleAnimation,
  kernelAnimation,
  structuredAnimation,
  type AnimationKernel,
} from './reanimated-animation'
function isUpdater<T>(next: T | ((current: T) => T)): next is (current: T) => T {
  return typeof next === 'function'
}
export class Mutable<T> implements SharedValue<T> {
  readonly source: Value<T>
  private listeners = new Map<number, () => void>()
  private animation: AnimationKernel | undefined
  private timers: ReturnType<typeof setTimeout>[] = []
  private structured: { cancel(): void } | undefined
  constructor(initial: T) {
    this.source = value(initial)
    sharedSources.set(this, this.source)
  }
  get value(): T {
    return this.get()
  }
  set value(next: T) {
    this.set(next)
  }
  get(): T {
    return this.source.get()
  }
  set(next: T | ((current: T) => T)): void {
    this.assign(next, false)
  }
  modify(modifier?: (current: T) => T, forceUpdate = true): void {
    this.assign(modifier ? modifier(this.get()) : this.get(), forceUpdate)
  }
  private assign(next: T | ((current: T) => T), forceUpdate: boolean): void {
    const definition = animationDefinition(next)
    if (definition) {
      this.animate(definition)
      return
    }
    this.cancel()
    this.source.set(isUpdater(next) ? next(this.get()) : next, forceUpdate)
  }
  animate(definition: NonNullable<ReturnType<typeof animationDefinition>>): void {
    const start = Date.now()
    const source: Value<unknown> = this.source
    if (kernelAnimation(definition) && numericSource(source)) {
      this.play(compileAnimation(definition, source.get(), start), start)
      return
    }
    this.cancel()
    const animation = structuredAnimation<T>(definition)
    animation.onStart(animation, this.get(), start, null)
    let frame = 0
    this.structured = {
      cancel() {
        cancelAnimationFrame(frame)
        animation.callback?.(false, animation.current)
      },
    }
    const tick = () => {
      const finished = animation.onFrame(animation, Date.now())
      this.source.set(animation.current)
      if (finished) {
        this.structured = undefined
        animation.callback?.(true, animation.current)
      } else frame = requestAnimationFrame(tick)
    }
    tick()
  }
  play(animation: AnimationKernel, start = Date.now()): void {
    const source = this.source
    if (!numericSource(source))
      throw new Error('numeric animation requires a numeric shared value')
    this.cancel()
    this.animation = animation
    const running = this.animation
    source.animate(running.kernel, running.output)
    const finish = () => {
      if (this.animation !== running) return
      this.animation = undefined
      source.stopAnimation()
      source.set(running.target)
    }
    for (const callback of this.animation.callbacks)
      this.timers.push(
        setTimeout(
          () => {
            if (callback.at >= start + running.duration) finish()
            callback.call(true, callback.target)
          },
          Math.max(0, callback.at - Date.now()),
        ),
      )
    this.timers.push(
      setTimeout(finish, Math.max(0, start + running.duration - Date.now())),
    )
  }
  cancel(): void {
    this.structured?.cancel()
    this.structured = undefined
    for (const timer of this.timers) clearTimeout(timer)
    this.timers = []
    if (!this.animation) return
    const running = this.animation
    this.animation = undefined
    this.source.stopAnimation()
    for (const callback of running.callbacks)
      if (callback.at > Date.now())
        callback.call(false, sampleAnimation(running, Date.now()))
  }
  addListener(id: number, listener: (current: T) => void): void {
    this.removeListener(id)
    this.listeners.set(
      id,
      this.source.subscribe(() => listener(this.get())),
    )
  }
  removeListener(id: number): void {
    this.listeners.get(id)?.()
    this.listeners.delete(id)
  }
  dispose(): void {
    this.cancel()
    for (const unsubscribe of this.listeners.values()) unsubscribe()
    this.listeners.clear()
  }
}
export function makeMutable<T>(initial: T): SharedValue<T> {
  return new Mutable(initial)
}
export function numericSource(source: Value<unknown>): source is Value<number> {
  return typeof source.get() === 'number'
}

export function useSharedValue<T>(initial: T): SharedValue<T> {
  const [mutable] = useState(() => new Mutable(initial))
  useEffect(() => () => mutable.dispose(), [mutable])
  return mutable
}

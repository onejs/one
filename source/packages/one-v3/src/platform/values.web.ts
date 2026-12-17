import { useState } from 'react'
import { isValue, markValue } from './valueBrand.web'
import { useCurrent } from './valueCurrent'
import { derivedValueHooks } from './valueDerivedHooks'
import { morphPath } from './web/morphPath'
import {
  resolveDecay,
  resolveSpring,
  sampleDecay,
  sampleInterpolation,
  sampleSpring,
  sampleTimeline,
  sampleTiming,
  timeline,
  validateInterpolation,
  type ResolvedBrowserDecay,
  type ResolvedBrowserSpring,
} from './web/valueMath'
import type {
  DecayConfig,
  InterpolationOptions,
  MotionSource,
  MotionStyle,
  RGBA,
  SpringConfig,
  TimelineSource,
  TimingConfig,
  Value,
} from './valueContract'

export type {
  DecayConfig,
  InterpolationExtrapolation,
  InterpolationOptions,
  Keyframe,
  MotionSource,
  MotionStyle,
  RGBA,
  SpringConfig,
  TimelineSource,
  TimingConfig,
  Value,
} from './valueContract'

declare module 'react' {
  interface HTMLAttributes<T> {
    motion?: MotionStyle | undefined
  }
  interface SVGAttributes<T> {
    motion?: MotionStyle | undefined
  }
}

type NumberInput = number | Value<number>

type ActiveAnimation =
  | {
      kind: 'timing'
      clock: number
      from: number
      to: number
      duration: number
      easing: readonly [number, number, number, number]
      settled?: (finished: boolean) => void
      timer?: ReturnType<typeof setTimeout>
    }
  | {
      kind: 'spring'
      clock: number
      spring: ResolvedBrowserSpring
      settled?: (finished: boolean) => void
      timer?: ReturnType<typeof setTimeout>
    }
  | {
      kind: 'decay'
      clock: number
      decay: ResolvedBrowserDecay
      settled?: (finished: boolean) => void
      timer?: ReturnType<typeof setTimeout>
    }
  | {
      kind: 'timeline'
      clock: number
      source: TimelineSource
      settled?: (finished: boolean) => void
      timer?: ReturnType<typeof setTimeout>
    }
  | {
      kind: 'linked'
      source: Value<number>
      settled?: (finished: boolean) => void
      timer?: undefined
    }

let collecting: Set<BrowserValue<unknown>> | null = null
let scheduled = false
let batchDepth = 0
let pending = new Set<BrowserValue<unknown>>()
const changed = new Set<BrowserValue<unknown>>()
const frameValues = new Set<BrowserValue<unknown>>()
let requestFrame: ((sample: () => void) => number) | undefined
let framePending = false

function sampleValuesOnFrames(request: typeof requestFrame): void {
  requestFrame = request
  if (requestFrame) scheduleFrame()
}

function sampleFrame(): void {
  framePending = false
  for (const source of [...frameValues]) source.get()
  flushValues()
  scheduleFrame()
}

function scheduleFrame(): void {
  if (!requestFrame || !frameValues.size || framePending) return
  framePending = true
  requestFrame(sampleFrame)
}

function schedule(): void {
  if (scheduled || batchDepth > 0) return
  scheduled = true
  queueMicrotask(flushValues)
}

function flushValues(): void {
  scheduled = false
  if (pending.size) {
    const ready = pending
    pending = new Set()
    for (const source of ready) source.settle()
    for (const source of ready) source.flush()
  }
  if (changed.size) {
    const notifyList = [...changed]
    changed.clear()
    for (const source of notifyList) source.notify()
  }
}

function batchValues(update: () => void): void {
  batchDepth++
  try {
    update()
  } finally {
    if (--batchDepth === 0) flushValues()
  }
}

function sampleActive(animation: ActiveAnimation, clock: number): number {
  if (animation.kind === 'linked') return animation.source.get()
  const elapsed = clock - animation.clock
  if (animation.kind === 'timeline') return sampleTimeline(animation.source, elapsed)
  if (animation.kind === 'decay') return sampleDecay(elapsed, animation.decay)
  if (animation.kind === 'timing') {
    return sampleTiming(
      animation.from,
      animation.to,
      elapsed,
      animation.duration,
      animation.easing,
    )
  }
  return sampleSpring(elapsed, animation.spring)
}

class BrowserValue<T> implements Value<T> {
  private current: unknown
  private published: unknown
  private animation: ActiveAnimation | undefined
  private linkedUnsubscribe: (() => void) | undefined
  private dirty = false
  private active = false
  private revision = 0
  private seen = new Map<BrowserValue<unknown>, number>()
  private computing = false
  private dependencies = new Set<BrowserValue<unknown>>()
  private dependents = new Set<BrowserValue<unknown>>()
  private listeners = new Set<() => void>()

  constructor(
    initial: T,
    private readonly compute?: () => T,
  ) {
    this.current = this.published = initial
    markValue(this)
  }

  get(): T
  get(): unknown {
    if (this.animation) {
      if (this.computing) throw new Error('cyclic derived value')
      this.computing = true
      const outer = collecting
      collecting = null
      let next: number
      try {
        next = sampleActive(this.animation, Date.now())
      } finally {
        this.computing = false
        collecting = outer
      }
      if (!Number.isFinite(next)) throw new Error('nonfinite motion value')
      if (!Object.is(next, this.current)) {
        this.current = next
        this.revision++
        this.invalidate()
        schedule()
      }
    }
    collecting?.add(this)
    if (this.compute && (this.dirty || !this.active)) this.evaluate()
    return this.current
  }

  set(next: T): void {
    if (this.animation) this.stopAnimation()
    if (this.compute) throw new Error('a derived or platform value is read-only')
    if (Object.is(this.current, next)) return
    this.current = next
    this.revision++
    this.invalidate()
    schedule()
  }

  sampleGesture(next: T): void {
    if (!this.animation) this.set(next)
  }

  sampleScroll(next: T): void {
    if (!this.animation) this.set(next)
  }

  setSource(source: MotionSource | Value<number>): Promise<boolean> {
    if (this.compute) throw new Error('derived or platform sources cannot be replaced')
    const current = this.get()
    if (typeof current !== 'number')
      throw new Error('motion sources require numeric values')

    const clock = Date.now()
    let running: ActiveAnimation
    let settleAt: { at: number; to: number } | undefined

    if (isValue(source)) {
      this.assertAcyclic(source)
      running = { kind: 'linked', source }
    } else if (source.kind === 'timeline') {
      running = { kind: 'timeline', clock, source }
      if (Number.isFinite(source.iterations))
        settleAt = { at: clock + source.duration * source.iterations, to: source.to }
    } else if (source.kind === 'timing') {
      const { duration, easing = [0, 0, 1, 1] } = source.config
      if (duration < 0) throw new Error('timing duration must be nonnegative')
      if (
        !Number.isFinite(source.to) ||
        !Number.isFinite(duration) ||
        easing.length !== 4 ||
        !easing.every(Number.isFinite)
      ) {
        throw new Error('invalid timing parameters')
      }
      running = {
        kind: 'timing',
        clock,
        from: current,
        to: source.to,
        duration,
        easing,
      }
      settleAt = { at: clock + duration, to: source.to }
    } else if (source.kind === 'spring') {
      const spring = resolveSpring(current, source.to, source.config)
      running = { kind: 'spring', clock, spring }
      settleAt = { at: clock + spring.durationMs, to: source.to }
    } else if (source.kind === 'decay') {
      const decay = resolveDecay(current, source.velocity, source.config)
      running = { kind: 'decay', clock, decay }
      settleAt = { at: clock + decay.durationMs, to: decay.to }
    } else {
      throw new Error('invalid motion source')
    }

    this.interrupt()
    this.detachLinked()
    this.animation = running
    if (this.active && running.kind === 'linked') this.attachLinked(running.source)
    this.observeFrame()

    const initial = sampleActive(running, Date.now())
    if (!Number.isFinite(initial)) throw new Error('nonfinite motion value')
    if (!Object.is(initial, this.current)) {
      this.current = initial
      this.revision++
      this.invalidate()
      schedule()
    }

    return new Promise<boolean>((resolve) => {
      running.settled = resolve
      if (!settleAt) return
      running.timer = setTimeout(
        () => {
          if (this.animation !== running) return
          running.settled = undefined
          this.stopAnimation()
          if (!Object.is(this.current, settleAt.to)) {
            this.current = settleAt.to
            this.revision++
            this.invalidate()
            schedule()
          }
          resolve(true)
        },
        Math.max(0, settleAt.at - Date.now()),
      )
    })
  }

  velocity(): number {
    if (!this.animation) return 0
    const now = Date.now()
    return (
      (sampleActive(this.animation, now) - sampleActive(this.animation, now - 8)) / 0.008
    )
  }

  stopAnimation(): void {
    if (!this.animation) return
    this.interrupt()
    this.get()
    this.detachLinked()
    this.animation = undefined
    this.observeFrame()
  }

  subscribe = (listener: () => void): (() => void) => {
    this.activate()
    this.listeners.add(listener)
    this.observeFrame()
    return () => {
      this.listeners.delete(listener)
      this.observeFrame()
      this.deactivate()
    }
  }

  private readSnapshot(): T
  private readSnapshot(): unknown {
    return this.animation ? this.current : this.get()
  }

  snapshot = (): T => this.readSnapshot()

  settle(): void {
    if (this.compute || this.animation?.kind === 'linked') this.get()
  }

  flush(): void {
    const before = this.published
    if (this.compute || this.animation?.kind === 'linked') this.get()
    this.dirty = false
    if (
      (this.compute || this.animation?.kind === 'linked') &&
      Object.is(before, this.current)
    )
      return
    this.published = this.current
    if (this.listeners.size) changed.add(this)
  }

  notify(): void {
    for (const listener of [...this.listeners]) listener()
  }

  private assertAcyclic(target: Value<number>): void {
    const queue: BrowserValue<unknown>[] = target instanceof BrowserValue ? [target] : []
    const visited = new Set<BrowserValue<unknown>>()
    while (queue.length) {
      const node = queue.pop()!
      if (node === this) throw new Error('cyclic derived value')
      if (visited.has(node)) continue
      visited.add(node)
      if (
        node.animation?.kind === 'linked' &&
        node.animation.source instanceof BrowserValue
      ) {
        queue.push(node.animation.source)
      }
      for (const dep of node.dependencies) queue.push(dep)
    }
  }

  private attachLinked(source: Value<number>): void {
    if (source instanceof BrowserValue) {
      if (!source.dependents.has(this)) {
        source.dependents.add(this)
        source.activate()
        source.observeFrame()
      }
      return
    }
    this.linkedUnsubscribe = source.subscribe(() => {
      const next = source.get()
      if (!Object.is(next, this.current)) {
        this.current = next
        this.revision++
        this.invalidate()
        schedule()
      }
    })
  }

  private detachLinked(): void {
    if (this.linkedUnsubscribe) {
      this.linkedUnsubscribe()
      this.linkedUnsubscribe = undefined
    }
    if (
      this.animation?.kind === 'linked' &&
      this.animation.source instanceof BrowserValue
    ) {
      const source = this.animation.source
      source.dependents.delete(this)
      source.observeFrame()
      source.deactivate()
    }
  }

  private interrupt(): void {
    if (!this.animation) return
    if (this.animation.timer !== undefined) clearTimeout(this.animation.timer)
    this.animation.settled?.(false)
    this.animation.settled = undefined
  }

  private observeFrame(): void {
    if (!requestFrame) return
    if (
      this.animation &&
      this.animation.kind !== 'linked' &&
      (this.listeners.size || this.dependents.size)
    ) {
      frameValues.add(this)
      scheduleFrame()
    } else {
      frameValues.delete(this)
    }
  }

  private invalidate(): void {
    if (this.dirty || !this.active) return
    this.dirty = true
    pending.add(this)
    for (const dependent of this.dependents) dependent.invalidate()
  }

  private evaluate(): void {
    if (this.computing) throw new Error('cyclic derived value')
    if (this.dirty && this.active && this.dependencies.size) {
      const outer = collecting
      collecting = null
      this.computing = true
      let same = true
      try {
        for (const input of this.dependencies) {
          input.get()
          if (this.seen.get(input) !== input.revision) same = false
        }
      } finally {
        collecting = outer
        this.computing = false
      }
      if (same) {
        this.dirty = false
        return
      }
    }
    this.computing = true
    const previous = collecting
    const dependencies = new Set<BrowserValue<unknown>>()
    collecting = dependencies
    let next: T
    try {
      next = this.compute!()
    } finally {
      collecting = previous
      this.computing = false
    }
    if (this.active) {
      for (const input of this.dependencies) {
        if (!dependencies.has(input)) {
          input.dependents.delete(this)
          input.observeFrame()
          input.deactivate()
        }
      }
      for (const input of dependencies) {
        if (input.dependents.has(this)) continue
        input.dependents.add(this)
        input.activate()
        input.observeFrame()
      }
    }
    this.dependencies = dependencies
    this.seen = new Map([...dependencies].map((input) => [input, input.revision]))
    if (!Object.is(this.current, next)) this.revision++
    this.current = next
    this.dirty = false
  }

  private activate(): void {
    if (this.active) return
    this.active = true
    if (this.compute) this.evaluate()
    if (this.animation?.kind === 'linked') this.attachLinked(this.animation.source)
  }

  private deactivate(): void {
    if (this.listeners.size || this.dependents.size) return
    if (this.animation?.kind === 'linked') this.detachLinked()
    for (const input of this.dependencies) {
      input.dependents.delete(this)
      input.observeFrame()
      input.deactivate()
    }
    this.dependencies.clear()
    this.seen.clear()
    this.active = this.dirty = false
    pending.delete(this)
  }
}

if (typeof globalThis.requestAnimationFrame === 'function') {
  sampleValuesOnFrames((sample) => globalThis.requestAnimationFrame(sample))
}

export { isValue }

const value = <T>(initial: T): Value<T> => new BrowserValue(initial)

const derive = <T>(compute: () => T): Value<T> => new BrowserValue(compute(), compute)

function interpolate(
  input: Value<number>,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options: InterpolationOptions = {},
): Value<number> {
  validateInterpolation(inputRange, outputRange)
  return derive(() => sampleInterpolation(input.get(), inputRange, outputRange, options))
}

function timing(to: number, config: TimingConfig = { duration: 300 }): MotionSource {
  return { kind: 'timing', to, config }
}

function spring(
  to: number,
  config: SpringConfig = { stiffness: 100, damping: 10, mass: 1 },
): MotionSource {
  return { kind: 'spring', to, config }
}

function decay(velocity: number, config: DecayConfig = {}): MotionSource {
  return { kind: 'decay', velocity, config }
}

const readNumber = (input: NumberInput): number =>
  typeof input === 'number' ? input : input.get()

const binary =
  (fn: (a: number, b: number) => number) =>
  (left: NumberInput, right: NumberInput): Value<number> =>
    derive(() => fn(readNumber(left), readNumber(right)))

const unary =
  (fn: (value: number) => number) =>
  (input: NumberInput): Value<number> =>
    derive(() => fn(readNumber(input)))

export function useValue<T>(initial: T): Value<T> {
  return useState(() => value(initial))[0]
}

export { useCurrent }

export const { useDerive, useDeriveFields, useInterpolate } = derivedValueHooks(
  derive,
  interpolate,
)

export const Values = Object.freeze({
  value,
  derive,
  interpolate,
  add: binary((a, b) => a + b),
  subtract: binary((a, b) => a - b),
  multiply: binary((a, b) => a * b),
  divide: binary((a, b) => (b === 0 ? 0 : a / b)),
  min: binary(Math.min),
  max: binary(Math.max),
  clamp: (input: NumberInput, lower: NumberInput, upper: NumberInput): Value<number> =>
    derive(() =>
      Math.min(Math.max(readNumber(input), readNumber(lower)), readNumber(upper)),
    ),
  exp: unary(Math.exp),
  abs: unary(Math.abs),
  greaterThan: binary((a, b) => (a > b ? 1 : 0)),
  atLeast: binary((a, b) => (a >= b ? 1 : 0)),
  spring,
  timing,
  decay,
  timeline,
  morphPath,
  batch: batchValues,
})

import type { CSSProperties } from 'react'

export type RGBA = readonly [number, number, number, number]

export type TimingConfig = {
  duration: number
  easing?: readonly [number, number, number, number]
}

export type Keyframe = {
  at: number
  value: number
  easing?: TimingConfig['easing']
}

export type TimelineDirection = 'normal' | 'reverse' | 'alternate' | 'alternate-reverse'

// as a KeyframeEffect's iterations and direction; Infinity repeats until replaced
export type TimelineOptions = {
  iterations?: number
  direction?: TimelineDirection
}

export type TimelineSource = {
  readonly kind: 'timeline'
  // one iteration
  readonly duration: number
  readonly iterations: number
  readonly direction: TimelineDirection
  // where a finite run comes to rest
  readonly to: number
  readonly stops: readonly number[]
}

export type SpringConfig = {
  stiffness: number
  damping: number
  mass: number
  velocity?: number
  restMs?: number
}

export type DecayConfig = {
  deceleration?: number
  clamp?: readonly [number, number]
  rubberBand?: boolean | number
}

export type MotionSource =
  | { kind: 'timing'; to: number; config: TimingConfig }
  | { kind: 'spring'; to: number; config: SpringConfig }
  | { kind: 'decay'; velocity: number; config: DecayConfig }
  | TimelineSource

export type InterpolationExtrapolation = 'extend' | 'clamp' | 'identity'

export type InterpolationOptions = {
  left?: InterpolationExtrapolation
  right?: InterpolationExtrapolation
}

export interface Value<T> {
  get(): T
  set(next: T): void
  sampleGesture(next: T): void
  sampleScroll(next: T): void
  setSource(source: MotionSource | Value<number>): Promise<boolean>
  stopAnimation(): void
  // units per second of the running animation, so a spring that takes over keeps its speed
  velocity(): number
  readonly subscribe: (listener: () => void) => () => void
  readonly snapshot: () => T
}

type MotionColor = 'backgroundColor' | 'borderColor' | 'shadowColor'
type MotionTransform =
  | 'x'
  | 'y'
  | 'scale'
  | 'rotate'
  | 'translateX'
  | 'translateY'
  | 'translateZ'
  | 'rotateX'
  | 'rotateY'
  | 'rotateZ'
  | 'scaleX'
  | 'scaleY'
  | 'scaleZ'

export type MotionStyle = Partial<
  Record<MotionTransform | Exclude<keyof CSSProperties, MotionColor>, Value<number>>
> &
  Partial<Record<MotionColor, Value<RGBA>>>

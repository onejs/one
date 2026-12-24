import { sampleKernel } from '@one/runtime/value/animation'
import { KernelBuilder, KERNEL_OP, type Kernel } from '@one/runtime/value/kernel-client'
import {
  withDecay as upstreamDecay,
  type WithDecayConfig,
} from 'react-native-reanimated/src/animation/decay/decay'
import { withDelay as upstreamDelay } from 'react-native-reanimated/src/animation/delay'
import { withRepeat as upstreamRepeat } from 'react-native-reanimated/src/animation/repeat'
import { withSequence as upstreamSequence } from 'react-native-reanimated/src/animation/sequence'
import { withSpring as upstreamSpring } from 'react-native-reanimated/src/animation/spring/spring'
import {
  GentleSpringConfig,
  GentleSpringConfigWithDuration,
  type SpringConfig,
} from 'react-native-reanimated/src/animation/spring/springConfigs'
import {
  calculateNewStiffnessToMatchDuration,
  checkIfConfigIsValid,
  criticallyDampedSpringCalculations,
  getEnergy,
  initialCalculations,
  isAnimationTerminatingCalculation,
  safeMergeConfigs,
  scaleZetaToMatchClamps,
  underDampedSpringCalculations,
  type DefaultSpringConfig,
  type SpringAnimation,
  type SpringConfigInner,
} from 'react-native-reanimated/src/animation/spring/springUtils'
import { withTiming as upstreamTiming } from 'react-native-reanimated/src/animation/timing'
import { Easing, type EasingFunctionFactory } from 'react-native-reanimated/src/Easing'
import type {
  AnimatableValue,
  ReduceMotion,
} from 'react-native-reanimated/src/commonTypes'

export { Easing }
export * from 'react-native-reanimated/src/animation/spring/springConfigs'
export type WithTimingConfig = {
  duration?: number
  easing?: ((progress: number) => number) | EasingFunctionFactory
  reduceMotion?: ReduceMotion
}
type Callback = (finished: boolean, current?: AnimatableValue) => void
type Animation<T extends AnimatableValue = AnimatableValue> =
  | { kind: 'timing'; to: T; config: WithTimingConfig; callback?: Callback }
  | { kind: 'spring'; to: T; config: SpringConfig; callback?: Callback }
  | { kind: 'decay'; config: WithDecayConfig; callback?: Callback }
  | { kind: 'delay'; delay: number; child: Animation<T> }
  | { kind: 'sequence'; children: Animation<T>[] }
  | {
      kind: 'repeat'
      child: Animation<T>
      count: number
      reverse: boolean
      callback?: Callback
      reduceMotion?: ReduceMotion
    }
const animations = new WeakMap<object, Animation>()

function animation(definition: Animation): object {
  const token = {}
  animations.set(token, definition)
  return token
}
export function animationDefinition(input: unknown): Animation | undefined {
  return input !== null && typeof input === 'object' ? animations.get(input) : undefined
}
export function animationTarget(definition: Animation): AnimatableValue {
  if (definition.kind === 'delay' || definition.kind === 'repeat')
    return animationTarget(definition.child)
  if (definition.kind === 'sequence') return animationTarget(definition.children.at(-1)!)
  if (definition.kind === 'decay') return 0
  return definition.to
}
export function withTiming<T extends AnimatableValue>(
  to: T,
  config?: WithTimingConfig,
  callback?: Callback,
): T
export function withTiming(
  to: AnimatableValue,
  config: WithTimingConfig = {},
  callback?: Callback,
): unknown {
  return animation({ kind: 'timing', to, config, callback })
}
export function withSpring<T extends AnimatableValue>(
  to: T,
  config?: SpringConfig,
  callback?: Callback,
): T
export function withSpring(
  to: AnimatableValue,
  config: SpringConfig = {},
  callback?: Callback,
): unknown {
  return animation({ kind: 'spring', to, config, callback })
}
export function withDecay(config: WithDecayConfig, callback?: Callback): number
export function withDecay(config: WithDecayConfig, callback?: Callback): unknown {
  return animation({ kind: 'decay', config, callback })
}
export function withDelay<T>(delay: number, child: T, reduceMotion?: string): T
export function withDelay(delay: number, child: unknown, reduceMotion?: string): unknown {
  const definition = animationDefinition(child)
  if (!definition) throw new Error('withDelay requires an animation')
  return animation({
    kind: 'delay',
    delay: reduceMotion === 'always' ? 0 : Math.max(0, delay),
    child: definition,
  })
}
export function withSequence<T>(...children: T[]): T
export function withSequence(...children: unknown[]): unknown {
  if (!children.length) throw new Error('withSequence requires at least one animation')
  return animation({
    kind: 'sequence',
    children: children.map((child) => {
      const definition = animationDefinition(child)
      if (!definition) throw new Error('withSequence requires animations')
      return definition
    }),
  })
}
export function withRepeat<T extends AnimatableValue>(
  child: T,
  count?: number,
  reverse?: boolean,
  callback?: Callback,
  reduceMotion?: ReduceMotion,
): T
export function withRepeat(
  child: unknown,
  count = 2,
  reverse = false,
  callback?: Callback,
  reduceMotion?: ReduceMotion,
): unknown {
  const definition = animationDefinition(child)
  if (!definition) throw new Error('withRepeat requires an animation')
  return animation({
    kind: 'repeat',
    child: definition,
    count,
    reverse,
    callback,
    reduceMotion,
  })
}
export type AnimationKernel = {
  kernel: Kernel
  output: number
  duration: number
  target: number
  callbacks: { at: number; target: number; call: Callback }[]
}

type KernelDefinition =
  | Extract<Animation<number>, { kind: 'timing' | 'spring' }>
  | { kind: 'delay'; delay: number; child: KernelDefinition }
  | { kind: 'sequence'; children: KernelDefinition[] }

export function kernelAnimation(definition: Animation): definition is KernelDefinition {
  if (definition.kind === 'repeat' || definition.kind === 'decay') return false
  if (definition.kind === 'delay') return kernelAnimation(definition.child)
  if (definition.kind === 'sequence') return definition.children.every(kernelAnimation)
  return typeof definition.to === 'number'
}

type StructuredAnimation<T> = {
  current: T
  onStart(
    animation: StructuredAnimation<T>,
    current: T,
    time: number,
    previous: null,
  ): void
  onFrame(animation: StructuredAnimation<T>, time: number): boolean
  callback?(finished: boolean, current?: T): void
}

export function structuredAnimation<T>(definition: Animation): StructuredAnimation<T> {
  function instantiate(definition: Animation): AnimatableValue {
    if (definition.kind === 'delay')
      return upstreamDelay(definition.delay, instantiate(definition.child))
    if (definition.kind === 'sequence')
      return upstreamSequence(...definition.children.map(instantiate))
    const callback = (finished?: boolean, current?: AnimatableValue) =>
      definition.callback?.(finished === true, current)
    if (definition.kind === 'decay') return upstreamDecay(definition.config, callback)
    if (definition.kind === 'repeat')
      return upstreamRepeat(
        instantiate(definition.child),
        definition.count,
        definition.reverse,
        callback,
        definition.reduceMotion,
      )
    return definition.kind === 'timing'
      ? upstreamTiming(definition.to, definition.config, callback)
      : upstreamSpring(definition.to, definition.config, callback)
  }
  const supplied: unknown = instantiate(definition)
  const result: unknown = typeof supplied === 'function' ? supplied() : supplied
  function isAnimation(input: unknown): input is StructuredAnimation<T> {
    return (
      input !== null &&
      typeof input === 'object' &&
      'current' in input &&
      'onStart' in input &&
      typeof input.onStart === 'function' &&
      'onFrame' in input &&
      typeof input.onFrame === 'function'
    )
  }
  if (!isAnimation(result)) throw new Error('Reanimated did not create an animation')
  return result
}

export function compileAnimation(
  definition: KernelDefinition,
  from: number,
  start: number,
  origin = 0,
): AnimationKernel {
  const builder = new KernelBuilder()
  const callbacks: AnimationKernel['callbacks'] = []
  const constant = (n: number) => builder.instruction(KERNEL_OP.constant, 0, 0, 0, n)
  const op = (
    name: 'add' | 'sub' | 'mul' | 'min' | 'max' | 'gte',
    a: number,
    b: number,
  ) => builder.instruction(KERNEL_OP[name], a, b)
  function append(
    definition: KernelDefinition,
    from: number,
    start: number,
  ): { output: number; duration: number; target: number } {
    if (definition.kind === 'delay') {
      const child = append(definition.child, from, start + definition.delay)
      const clock = builder.instruction(KERNEL_OP.input, 0, 0, 0, start)
      return {
        ...child,
        output: builder.instruction(
          KERNEL_OP.select,
          op('gte', clock, constant(definition.delay)),
          child.output,
          constant(from),
        ),
        duration: definition.delay + child.duration,
      }
    }
    if (definition.kind === 'sequence') {
      let result = { output: constant(from), duration: 0, target: from }
      for (const child of definition.children) {
        const next = append(child, result.target, start + result.duration)
        const clock = builder.instruction(KERNEL_OP.input, 0, 0, 0, start)
        result = {
          output: builder.instruction(
            KERNEL_OP.select,
            op('gte', clock, constant(result.duration)),
            next.output,
            result.output,
          ),
          duration: result.duration + next.duration,
          target: next.target,
        }
      }
      return result
    }
    const clock = builder.instruction(KERNEL_OP.input, 0, 0, 0, start)
    let duration = 0,
      output = constant(definition.to)
    if (definition.config.reduceMotion === 'always') {
      if (definition.callback)
        callbacks.push({ at: start, target: definition.to, call: definition.callback })
      return { output, duration, target: definition.to }
    }
    if (definition.kind === 'timing') {
      duration = Math.max(0, definition.config.duration ?? 300)
      const easingConfig = definition.config.easing ?? Easing.inOut(Easing.quad)
      const easing =
        typeof easingConfig === 'function' ? easingConfig : easingConfig.factory()
      if (duration > 0) {
        const count = Math.max(2, Math.ceil(duration) + 1)
        const samples = Array.from(
          { length: count },
          (_, i) => from + (definition.to - from) * easing(i / (count - 1)),
        )
        samples[0] = from
        samples[count - 1] = definition.to
        output = builder.instruction(
          KERNEL_OP.sampledCurve,
          clock,
          builder.table(samples),
          count,
          duration / (count - 1),
        )
      }
    } else {
      const config: DefaultSpringConfig & SpringConfigInner = safeMergeConfigs<
        DefaultSpringConfig & SpringConfigInner
      >(
        {
          ...GentleSpringConfig,
          ...GentleSpringConfigWithDuration,
          overshootClamping: false,
          energyThreshold: 6e-9,
          velocity: 0,
          reduceMotion: undefined,
          clamp: undefined,
          useDuration: !!(definition.config.duration || definition.config.dampingRatio),
          skipAnimation: false,
        },
        definition.config,
      )
      config.skipAnimation = !checkIfConfigIsValid(config) || config.duration === 0
      if (!config.skipAnimation) {
        const x0 = from - definition.to
        let velocity = config.velocity
        if (
          (definition.to > from && velocity < 0) ||
          (definition.to < from && velocity > 0)
        )
          velocity = 0
        if (config.useDuration)
          config.stiffness = calculateNewStiffnessToMatchDuration(x0, config, velocity)
        const frequencies = initialCalculations(config.stiffness, config)
        const state: SpringAnimation & { current: number; toValue: number } = {
          ...frequencies,
          current: from,
          toValue: definition.to,
          velocity,
          startValue: x0,
          initialEnergy: getEnergy(x0, config.velocity, config.stiffness, config.mass),
          lastTimestamp: start,
          startTimestamp: start,
          onStart() {},
          onFrame() {
            return false
          },
        }
        if (config.clamp) state.zeta = scaleZetaToMatchClamps(state, config.clamp)
        const sample = (ms: number) => {
          const args = {
            zeta: state.zeta,
            v0: velocity,
            x0,
            omega0: state.omega0,
            omega1: state.omega1,
            t: ms / 1000,
          }
          const next =
            state.zeta < 1
              ? underDampedSpringCalculations(state, args)
              : criticallyDampedSpringCalculations(state, args)
          state.current = next.position
          state.velocity = next.velocity
          return isAnimationTerminatingCalculation(state, config)
        }
        // use the upstream spring equations to locate its first terminal millisecond.
        while (duration < 60000 && !sample(duration)) duration++
        if (duration === 60000)
          throw new Error('spring does not settle within one minute')
        const samples = Array.from({ length: Math.max(2, duration + 1) }, (_, i) => {
          sample(i)
          return state.current
        })
        samples[0] = from
        samples[samples.length - 1] = definition.to
        output = builder.instruction(
          KERNEL_OP.sampledCurve,
          clock,
          builder.table(samples),
          samples.length,
          1,
        )
      }
    }
    if (definition.callback)
      callbacks.push({
        at: start + duration,
        target: definition.to,
        call: definition.callback,
      })
    return { output, duration, target: definition.to }
  }
  const result = append(definition, from, start)
  if (origin) {
    result.output = op('sub', result.output, constant(origin))
    result.target -= origin
  }
  return { ...result, kernel: builder, callbacks }
}
export function sampleAnimation(animation: AnimationKernel, now: number): number {
  return sampleKernel(animation.kernel, [now])[animation.output]!
}

import { NativeImage } from '@one/runtime/react-native/native-image'
import { Text as CoreText } from '@one/runtime/react-native/Text'
import { View as CoreView } from '@one/runtime/react-native/View'
import {
  value,
  derive,
  kernelValue,
  interpolate,
  type Value,
} from '@one/runtime/value/client'
import {
  KernelBuilder,
  KERNEL_OP,
  KERNEL_LEAF_KIND,
} from '@one/runtime/value/kernel-client'
import {
  forwardRef,
  useMemo,
  useState,
  type ComponentType,
  type ElementType,
  type ForwardRefExoticComponent,
  type PropsWithoutRef,
  type RefAttributes,
} from 'react'
import Easing from 'react-native/Libraries/Animated/Easing'
import { springLeaf } from './animatedSpring'
import type { AnimationKernel } from '@one/runtime/react-native/reanimated-animation'
declare function require(
  id: string,
): typeof import('@one/runtime/react-native/reanimated-animation')
import { registerAnimatedStyle } from '@one/runtime/react-native/reanimated-style'
import { Mutable } from '@one/runtime/react-native/reanimated-value'
import { ScrollView as NativeScrollView } from '@one/runtime/react-native/scroll-view'
import {
  parallel,
  sequence,
  type AnimatedEndCallback,
  type CompositeAnimation,
} from './shared/animated-groups'
import type { SootSimStyle } from '../../src/engine/types'
import type { SpringInput } from '@one/runtime/value/springContract'

export { parallel, sequence }

type InterpolationConfig = {
  inputRange: readonly number[]
  outputRange: readonly number[] | readonly string[]
  extrapolate?: 'extend' | 'clamp' | 'identity'
  extrapolateLeft?: 'extend' | 'clamp' | 'identity'
  extrapolateRight?: 'extend' | 'clamp' | 'identity'
}
const NUMBER = /[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?/g
// radians per unit: core transforms take radians
const ANGLE: Record<string, number> = {
  deg: Math.PI / 180,
  grad: Math.PI / 200,
  rad: 1,
  turn: 2 * Math.PI,
}
class AnimatedNode {
  constructor(readonly source: Value<number>) {}
  __getValue(): number {
    return this.source.get()
  }
  interpolate(config: InterpolationConfig): AnimatedNode | AnimatedText {
    const options = {
      left: config.extrapolateLeft ?? config.extrapolate,
      right: config.extrapolateRight ?? config.extrapolate,
      allowRepeatedStops: true,
    }
    const outputs: readonly (number | string)[] = config.outputRange
    if (outputs.every((output): output is number => typeof output === 'number'))
      return new AnimatedNode(
        interpolate(this.source, config.inputRange, outputs, options),
      )
    // react native interpolates each number of output strings sharing one pattern
    const strings = outputs.map(String)
    const template = strings[0]!.split(NUMBER)
    const numbers = strings.map((output) => (output.match(NUMBER) ?? []).map(Number))
    if (strings.some((output) => output.split(NUMBER).join() !== template.join()))
      throw new Error(`invalid pattern ${strings.join(', ')}`)
    const factor = template.length === 2 && !template[0] ? ANGLE[template[1]!] : undefined
    if (factor) {
      const radians = interpolate(
        this.source,
        config.inputRange,
        numbers.map(([n]) => n! * factor),
        options,
      )
      return new AnimatedText(
        derive(() => `${radians.get() / factor}${template[1]}`),
        radians,
      )
    }
    const channels = numbers[0]!.map((_, at) =>
      interpolate(
        this.source,
        config.inputRange,
        numbers.map((list) => list[at]!),
        options,
      ),
    )
    return new AnimatedText(
      derive(() =>
        template.reduce(
          (text, part, at) => text + part + (channels[at] ? channels[at].get() : ''),
          '',
        ),
      ),
    )
  }
}
// a string interpolation: its text, and the radians a native transform channel
// takes when it is one angle
class AnimatedText {
  constructor(
    readonly text: Value<string>,
    readonly native?: Value<number>,
  ) {}
  __getValue(): string {
    return this.text.get()
  }
}
export class AnimatedValue extends AnimatedNode {
  private readonly mutable: Mutable<number>
  private readonly offset: Value<number>
  private readonly initial: number
  private listenerId = 0
  private readonly listeners = new Map<string, () => void>()
  constructor(initial: number, _config?: { useNativeDriver?: boolean }) {
    const mutable = new Mutable(initial),
      offset = value(0),
      builder = new KernelBuilder()
    const a = builder.instruction(KERNEL_OP.input, 1),
      b = builder.instruction(KERNEL_OP.input, 2)
    super(
      kernelValue(builder, builder.instruction(KERNEL_OP.add, a, b), [
        mutable.source,
        offset,
      ]),
    )
    this.mutable = mutable
    this.offset = offset
    this.initial = initial
  }
  setValue(next: number): void {
    this.mutable.set(next)
  }
  get _value(): number {
    return this.mutable.get()
  }
  setOffset(next: number): void {
    this.offset.set(next)
  }
  flattenOffset(): void {
    const next = this.__getValue()
    this.mutable.set(next)
    this.offset.set(0)
  }
  extractOffset(): void {
    this.offset.set(this.__getValue())
    this.mutable.set(0)
  }
  stopAnimation(callback?: (current: number) => void): void {
    this.mutable.cancel()
    callback?.(this.__getValue())
  }
  resetAnimation(callback?: (current: number) => void): void {
    this.stopAnimation(callback)
    this.mutable.set(this.initial)
  }
  addListener(listener: (state: { value: number }) => void): string {
    const id = String(++this.listenerId)
    this.listeners.set(
      id,
      this.source.subscribe(() => listener({ value: this.__getValue() })),
    )
    return id
  }
  removeListener(id: string): void {
    this.listeners.get(id)?.()
    this.listeners.delete(id)
  }
  removeAllListeners(): void {
    for (const remove of this.listeners.values()) remove()
    this.listeners.clear()
  }
  hasListeners(): boolean {
    return this.listeners.size > 0
  }
  playKernel(animation: AnimationKernel, start: number): void {
    this.mutable.play(animation, start)
  }
  follow(source: Value<number>): void {
    this.mutable.cancel()
    const builder = new KernelBuilder()
    this.mutable.source.setSource({
      kernel: builder,
      outputs: builder.instruction(KERNEL_OP.input, 1),
      inputs: [source],
    })
  }
}
type TimingConfig = {
  toValue: number
  duration?: number
  delay?: number
  easing?: (progress: number) => number
  useNativeDriver: boolean
  isInteraction?: boolean
}
export function timing(target: AnimatedValue, config: TimingConfig): CompositeAnimation {
  return {
    start(callback) {
      const {
        withTiming,
        withDelay,
      } = require('@one/runtime/react-native/reanimated-animation')
      const token = withTiming(
        config.toValue,
        {
          duration: config.duration ?? 500,
          easing: config.easing ?? Easing.inOut(Easing.ease),
        },
        (finished) => callback?.({ finished }),
      )
      target.setValue(config.delay ? withDelay(config.delay, token) : token)
    },
    stop: () => target.stopAnimation(),
    reset: () => target.resetAnimation(),
  }
}
export function spring(
  target: AnimatedValue,
  config: SpringInput & { toValue: number; delay?: number; useNativeDriver: boolean },
): CompositeAnimation {
  return {
    start(callback) {
      const groups = [
        config.stiffness !== undefined ||
          config.damping !== undefined ||
          config.mass !== undefined,
        config.bounciness !== undefined || config.speed !== undefined,
        config.tension !== undefined || config.friction !== undefined,
      ]
      if (groups.filter(Boolean).length > 1)
        throw new Error('spring physics configurations cannot be mixed')
      const start = Date.now(),
        delay = Math.max(0, config.delay ?? 0)
      const leaf = springLeaf(target._value, config.toValue, config, start + delay)
      if (!leaf)
        throw new Error('spring requires finite physics and a settling trajectory')
      const builder = new KernelBuilder()
      const restMs = leaf[7]
      const output = builder.instruction(
        KERNEL_OP.leaf,
        KERNEL_LEAF_KIND.spring,
        builder.table(leaf),
      )
      target.playKernel(
        {
          kernel: builder,
          output,
          duration: delay + restMs,
          target: config.toValue,
          callbacks: callback
            ? [
                {
                  at: start + delay + restMs,
                  target: config.toValue,
                  call: (finished) => callback({ finished }),
                },
              ]
            : [],
        },
        start,
      )
    },
    stop: () => target.stopAnimation(),
    reset: () => target.resetAnimation(),
  }
}
function arithmetic(
  op: 'add' | 'sub' | 'mul' | 'quotient',
  a: AnimatedNode | number,
  b: AnimatedNode | number,
): AnimatedNode {
  const builder = new KernelBuilder(),
    inputs: Value<number>[] = []
  const read = (input: AnimatedNode | number) => {
    if (typeof input === 'number')
      return builder.instruction(KERNEL_OP.constant, 0, 0, 0, input)
    inputs.push(input.source)
    return builder.instruction(KERNEL_OP.input, inputs.length)
  }
  return new AnimatedNode(
    kernelValue(builder, builder.instruction(KERNEL_OP[op], read(a), read(b)), inputs),
  )
}
export const add = (a: AnimatedNode | number, b: AnimatedNode | number) =>
  arithmetic('add', a, b)
export const subtract = (a: AnimatedNode | number, b: AnimatedNode | number) =>
  arithmetic('sub', a, b)
export const multiply = (a: AnimatedNode | number, b: AnimatedNode | number) =>
  arithmetic('mul', a, b)
export const divide = (a: AnimatedNode | number, b: AnimatedNode | number) =>
  arithmetic('quotient', a, b)
export function delay(milliseconds: number): CompositeAnimation {
  let timer: ReturnType<typeof setTimeout> | undefined
  let complete: AnimatedEndCallback | undefined
  return {
    start(callback) {
      complete = callback
      timer = setTimeout(() => {
        timer = undefined
        complete = undefined
        callback?.({ finished: true })
      }, milliseconds)
    },
    stop() {
      if (timer === undefined) return
      clearTimeout(timer)
      timer = undefined
      const callback = complete
      complete = undefined
      callback?.({ finished: false })
    },
    reset() {
      this.stop()
    },
  }
}
function animatedStyle(input: unknown): SootSimStyle {
  const flat: Record<string, unknown> = {}
  function flatten(current: unknown): void {
    if (Array.isArray(current)) {
      for (const item of current) flatten(item)
    } else if (current && typeof current === 'object') Object.assign(flat, current)
  }
  flatten(input)
  const outputs = new Map<string, Value<number>>()
  // a key holding a string interpolation that no native channel carries stays dynamic
  const textKeys = new Set<string>()
  function read(current: unknown, path: string): unknown {
    if (current instanceof AnimatedText) {
      if (current.native) outputs.set(path, current.native)
      else textKeys.add(path.split('.')[0]!)
      return current.__getValue()
    }
    if (current instanceof AnimatedNode) {
      outputs.set(path, current.source)
      return current.__getValue()
    }
    if (Array.isArray(current))
      return current.map((item, i) => read(item, `${path}.${i}`))
    if (current && typeof current === 'object')
      return Object.fromEntries(
        Object.entries(current).map(([key, item]) => [key, read(item, `${path}.${key}`)]),
      )
    return current
  }
  const source = derive(() => {
    const result: SootSimStyle = {}
    for (const [key, current] of Object.entries(flat))
      Reflect.set(result, key, read(current, key))
    return result
  })
  const initial = source.get()
  for (const path of outputs.keys())
    if (textKeys.has(path.split('.')[0]!)) outputs.delete(path)
  if (outputs.size || textKeys.size) registerAnimatedStyle(initial, source, outputs)
  return initial
}
export function createAnimatedComponent<P extends object>(
  Component: ComponentType<P>,
): ForwardRefExoticComponent<
  PropsWithoutRef<P & { style?: unknown }> & RefAttributes<unknown>
>
export function createAnimatedComponent(Component: ElementType) {
  return forwardRef<unknown, Record<string, unknown>>(
    function AnimatedComponent(props, ref) {
      const style = useMemo(() => animatedStyle(props.style), [props.style])
      return <Component {...props} style={style} ref={ref} />
    },
  )
}
type EventMapping = AnimatedValue | { [key: string]: EventMapping } | null
export function event(
  mapping: readonly EventMapping[],
  config: {
    useNativeDriver: boolean
    listener?: (...args: unknown[]) => void
  },
) {
  function update(mapping: EventMapping, value: unknown): void {
    if (mapping instanceof AnimatedValue) {
      if (typeof value === 'number') mapping.setValue(value)
    } else if (mapping && value && typeof value === 'object') {
      for (const [key, child] of Object.entries(mapping))
        update(child, Reflect.get(value, key))
    }
  }
  return (...args: unknown[]) => {
    for (let index = 0; index < mapping.length; index++)
      update(mapping[index], args[index])
    config.listener?.(...args)
  }
}
export function useAnimatedValue(
  initial: number,
  config?: { useNativeDriver?: boolean },
) {
  const [value] = useState(() => new AnimatedValue(initial, config))
  return value
}

export { AnimatedValue as Value }
export const View = createAnimatedComponent(CoreView)
export const Text = createAnimatedComponent(CoreText)
export const Image = createAnimatedComponent(NativeImage)
export const ScrollView = createAnimatedComponent(NativeScrollView)
const Animated = {
  Value: AnimatedValue,
  timing,
  spring,
  add,
  subtract,
  multiply,
  divide,
  delay,
  sequence,
  parallel,
  createAnimatedComponent,
  event,
  View,
  Text,
  Image,
  ScrollView,
}
export default Animated

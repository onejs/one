import { tagForInstance } from '@one/runtime/native/tags'
import { measureCoreNode } from '@one/runtime/native/ui-node'
import { NativeImage } from '@one/runtime/react-native/native-image'
import { Text } from '@one/runtime/react-native/Text'
import { View } from '@one/runtime/react-native/View'
import { kernelValue, derive, flushValues, type Value } from '@one/runtime/value/client'
import { KernelBuilder, KERNEL_OP } from '@one/runtime/value/kernel-client'
import { lowerWorkletKernel } from '@one/runtime/value/worklet'
import {
  commitHostMutation,
  CoreContext,
  PeachInstance,
} from '@one/runtime/web/react-client'
import { rnInlineStyle } from '@one/runtime/web/rn-inline-style'
import {
  createContext,
  forwardRef,
  useCallback,
  useContext,
  useEffect,
  useInsertionEffect,
  useLayoutEffect,
  useRef,
  useState,
  type ComponentType,
  type DependencyList,
  type ElementType,
  type ForwardRefExoticComponent,
  type PropsWithoutRef,
  type ReactNode,
  type Ref,
  type RefAttributes,
  type RefObject,
} from 'react'
import { FlatList, type FlatListProps } from 'react-native'
import {
  getLoggerConfig,
  updateLoggerConfig,
  type LoggerConfig,
} from 'react-native-reanimated/src/common/logger'
import {
  addWhitelistedNativeProps,
  addWhitelistedUIProps,
} from 'react-native-reanimated/src/deprecated'
import { interpolate, clamp } from 'react-native-reanimated/src/interpolation'
import AccessibilityInfo from 'react-native/Libraries/Components/AccessibilityInfo/AccessibilityInfo'
import { findNodeHandle, instanceForTag } from './native-renderer'
import { animationDefinition, animationTarget } from './reanimated-animation'
import { animatedEventHandler } from './reanimated-events'
import { Mutable, numericSource } from './reanimated-value'
import { runOnUI, runOnUISync } from './reanimated-worklets'
import { ScrollView } from './scroll-view'
import type { WorkletKernel } from '@one/runtime/kernel/worklet-kernel'
import type { PeachCore, PeachRect } from '@one/runtime/web/coreContract'
export { makeMutable } from './reanimated-value'
import {
  sharedSources,
  useSharedSource,
  type SharedValue,
  type DerivedValue,
} from '@one/runtime/value/reanimated-source'
import {
  registerExitingAnimation,
  runExitingAnimation,
  runLayoutAnimation,
  runLayoutTransition,
  type LayoutAnimationBuilder,
} from './reanimated-layout'
import { registerAnimatedStyle, attachAnimatedStyleInputs } from './reanimated-style'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { AnimatableValue } from 'react-native-reanimated/src/commonTypes'

export { interpolateColor } from 'react-native-reanimated/src/interpolateColor'
export {
  useScrollOffset,
  useScrollOffset as useScrollViewOffset,
} from 'react-native-reanimated/src/hook/useScrollOffset.native'
export { useHandler } from 'react-native-reanimated/src/hook/useHandler'
export { useEvent } from 'react-native-reanimated/src/hook/useEvent'
export { useAnimatedScrollHandler } from 'react-native-reanimated/src/hook/useAnimatedScrollHandler'
export * from './reanimated-animation'
export * from './reanimated-layout'
export {
  useSharedSource,
  type SharedValue,
  type DerivedValue,
} from '@one/runtime/value/reanimated-source'
export { runOnJS, runOnUI } from './reanimated-worklets'
export {
  Extrapolation,
  interpolate,
  clamp,
} from 'react-native-reanimated/src/interpolation'
export { ReanimatedLogLevel } from 'react-native-reanimated/src/common/logger'
export function configureReanimatedLogger(config: LoggerConfig): void {
  updateLoggerConfig(getLoggerConfig(), config)
}
export { ReduceMotion } from 'react-native-reanimated/src/commonTypes'
export function useReducedMotion(): boolean {
  const [enabled, setEnabled] = useState(false)
  useEffect(() => {
    let mounted = true
    void AccessibilityInfo.isReduceMotionEnabled().then((value) => {
      if (mounted) setEnabled(value)
    })
    return () => {
      mounted = false
    }
  }, [])
  return enabled
}
export type FrameInfo = {
  timestamp: number
  timeSincePreviousFrame: number | null
  timeSinceFirstFrame: number
}
class FrameCallback {
  isActive = false
  callbackId = -1
  private request: number | undefined
  private first: number | null = null
  private previous: number | null = null
  constructor(public callback: (frame: FrameInfo) => void) {}
  setCallback(callback: (frame: FrameInfo) => void): void {
    this.callback = callback
  }
  setActive(active: boolean): void {
    if (this.isActive === active) return
    this.isActive = active
    if (!active) {
      if (this.request !== undefined) cancelAnimationFrame(this.request)
      this.request = undefined
      this.first = this.previous = null
      return
    }
    this.request = requestAnimationFrame(this.tick)
    this.callbackId = this.request
  }
  private tick = (timestamp: number) => {
    if (!this.isActive) return
    if (this.first === null) this.first = timestamp
    runOnUISync(this.callback, {
      timestamp,
      timeSincePreviousFrame: this.previous === null ? null : timestamp - this.previous,
      timeSinceFirstFrame: timestamp - this.first,
    })
    this.previous = timestamp
    flushValues()
    if (this.isActive) this.request = requestAnimationFrame(this.tick)
  }
}
export function useFrameCallback(callback: (frame: FrameInfo) => void, autostart = true) {
  const [controller] = useState(() => new FrameCallback(callback))
  useLayoutEffect(() => {
    controller.setCallback(callback)
  }, [controller, callback])
  useEffect(() => {
    controller.setActive(autostart)
    return () => controller.setActive(false)
  }, [controller, autostart])
  return controller
}
export function useAnimatedRef<T>() {
  const [ref] = useState(() => {
    type Observer = (tag: number | null) => void | (() => void)
    const observers = new Map<Observer, ReturnType<Observer>>()
    const ref: {
      (host?: T | null): number | null
      current: T | null
      value: PeachInstance | null
      getTag(): number | null
      observe(observer: Observer): () => void
    } = Object.assign(
      (host?: T | null) => {
        if (host !== undefined && host !== ref.current) {
          ref.current = host
          const tag = ref.getTag()
          ref.value = tag === null ? null : instanceForTag(tag)
          for (const [observer, cleanup] of observers) {
            cleanup?.()
            observers.set(observer, tag === null ? undefined : observer(tag))
          }
          return tag
        }
        return ref.getTag()
      },
      {
        current: null,
        value: null,
        getTag: () => findNodeHandle(ref.current),
        observe(observer: Observer) {
          observers.set(observer, observer(ref.getTag()))
          return () => {
            observers.get(observer)?.()
            observers.delete(observer)
          }
        },
      },
    )
    return ref
  })
  return ref
}
export function setNativeProps(
  ref: { readonly value: PeachInstance | null },
  updates: object,
) {
  const host = ref.value
  if (!host) return
  const style = { ...host.rnStyleFacts?.style, ...rnInlineStyle(updates) }
  commitHostMutation(host, (txn) => host.setRnStyle(txn, style))
}

export function measure(ref: { current: unknown }) {
  return measureCoreNode(ref.current)
}

export function scrollTo(
  ref: { current: unknown },
  x: number,
  y: number,
  animated: boolean,
): void {
  const host = ref.current
  if (
    host &&
    typeof host === 'object' &&
    'scrollTo' in host &&
    typeof host.scrollTo === 'function'
  )
    host.scrollTo({ x, y, animated })
}

const animatedPropsSources = new WeakMap<object, Value<object>>()
export function useAnimatedProps<T extends object>(
  updater: KernelUpdater<T>,
  deps?: DependencyList,
): T {
  return useUpdaterResult(
    () => {
      const source = derive(runOnUI(updater))
      const initial = source.get()
      animatedPropsSources.set(initial, source)
      return initial
    },
    updaterDependencies(updater, deps),
  )
}

export { useSharedValue } from './reanimated-value'
export function cancelAnimation<T>(shared: SharedValue<T>): void {
  shared.set(shared.get())
}
type KernelUpdater<T> = (() => T) & {
  __peachKernel?: WorkletKernel
  __closure?: readonly unknown[]
}
function updaterDependencies<T>(
  updater: KernelUpdater<T>,
  deps?: DependencyList,
): DependencyList {
  if (deps) return deps
  if (!updater.__closure) return [updater]
  if (!updater.__peachKernel) return updater.__closure
  const used = new Set<number>()
  for (const step of updater.__peachKernel.steps) {
    if (step[0] === 'shared' || step[0] === 'closure' || step[0] === 'clamp')
      used.add(step[1])
    if (step[0] === 'interpolate') {
      used.add(step[1])
      for (const side of step[5]) if (Array.isArray(side)) used.add(side[1])
    }
  }
  return [...used].map((slot) => updater.__closure?.[slot])
}
class UpdaterCache<T> {
  constructor(
    private deps: DependencyList,
    private result: T,
  ) {}
  resolve(create: () => T, deps: DependencyList): T {
    if (
      this.deps.length !== deps.length ||
      deps.some((value, index) => !Object.is(value, this.deps[index]))
    ) {
      this.result = create()
      this.deps = deps
    }
    return this.result
  }
}
function useUpdaterResult<T>(create: () => T, deps: DependencyList): T {
  const [cache] = useState(() => new UpdaterCache(deps, create()))
  return cache.resolve(create, deps)
}
function compileUpdater<T>(
  core: PeachCore | null,
  updater: KernelUpdater<T>,
): Map<string, Value<number>> | undefined {
  const recipe = updater.__peachKernel,
    closure = updater.__closure
  if (!core || !recipe || recipe.kind !== 'style' || !closure) return
  const builder = new KernelBuilder(),
    inputs: Value<number>[] = []
  const slots = lowerWorkletKernel(
    core,
    recipe,
    {
      shared(slot) {
        const held = closure[slot]
        const source =
          held !== null && typeof held === 'object' ? sharedSources.get(held) : undefined
        if (!source || !numericSource(source)) return
        let index = inputs.indexOf(source)
        if (index < 0) {
          index = inputs.length
          inputs.push(source)
        }
        return builder.instruction(KERNEL_OP.input, index + 1)
      },
      number(slot) {
        const held = closure[slot]
        return typeof held === 'number' && Number.isFinite(held) ? held : undefined
      },
      fn(slot) {
        return closure[slot] === interpolate
          ? 'interpolate'
          : closure[slot] === clamp
            ? 'clamp'
            : undefined
      },
      member(slot, key) {
        const held = closure[slot]
        const member =
          held !== null && typeof held === 'object' ? Reflect.get(held, key) : undefined
        return typeof member === 'string' ? member : undefined
      },
    },
    builder,
  )
  if (!slots) return
  return new Map(
    recipe.outputs.map(([path, slot]) => [
      path,
      kernelValue(builder, slots[slot]!, inputs),
    ]),
  )
}
export function useDerivedValue<T>(
  updater: KernelUpdater<T>,
  deps?: DependencyList,
): DerivedValue<T>
export function useDerivedValue(
  updater: KernelUpdater<unknown>,
  deps?: DependencyList,
): DerivedValue<unknown> {
  const core = useContext(CoreContext)
  const held = useUpdaterResult(
    () => {
      const compiled = compileUpdater(core, updater)?.get('value')
      if (core && compiled)
        return {
          source: compiled,
          activate() {
            compiled.attach(core)
            return () => compiled.detach(core)
          },
        }
      const updates = derive(runOnUI(updater))
      const initial = updates.get()
      const definition = animationDefinition(initial)
      const mutable = new Mutable(definition ? animationTarget(definition) : initial)
      return {
        source: mutable.source,
        activate() {
          const update = () => mutable.set(updates.get())
          const unsubscribe = updates.subscribe(update)
          update()
          return () => {
            unsubscribe()
            mutable.dispose()
          }
        },
      }
    },
    updaterDependencies(updater, deps),
  )
  useLayoutEffect(() => held.activate?.(), [held])
  return useSharedSource(held.source)
}
export function useAnimatedReaction<T>(
  prepare: KernelUpdater<T>,
  react: (current: T, previous: T | null) => void,
  deps?: DependencyList,
): void {
  const source = useUpdaterResult(
    () => derive(runOnUI(prepare)),
    updaterDependencies(prepare, deps),
  )
  const reaction = useRef(react)
  useLayoutEffect(() => {
    reaction.current = react
  }, [react])
  useLayoutEffect(() => {
    let previous: T | null = null
    const run = () => {
      const current = source.get()
      runOnUISync(reaction.current, current, previous)
      previous = current
    }
    const unsubscribe = source.subscribe(run)
    run()
    return unsubscribe
  }, [source])
}

export function useAnimatedStyle<T extends NativeStyle>(
  updater: KernelUpdater<T>,
  deps?: DependencyList,
): T {
  const core = useContext(CoreContext)
  const [motions] = useState(
    () =>
      new Map<
        string,
        { value: Mutable<AnimatableValue>; target: AnimatableValue; version: number }
      >(),
  )
  useEffect(
    () => () => {
      for (const motion of motions.values()) {
        motion.version++
        motion.value.dispose()
      }
    },
    [motions],
  )
  return useUpdaterResult(
    () => {
      const outputs = compileUpdater(core, updater) ?? new Map<string, Value<number>>()
      let observe = false
      function resolve(input: unknown, path: string): unknown {
        const definition = animationDefinition(input)
        if (definition) {
          observe = true
          const target = animationTarget(definition)
          let motion = motions.get(path)
          if (!motion) {
            motion = { value: new Mutable(target), target, version: 0 }
            motions.set(path, motion)
          } else if (motion.target !== target) {
            motion.target = target
            const pending = motion,
              version = ++motion.version
            queueMicrotask(() => {
              if (pending.version === version) pending.value.animate(definition)
            })
          }
          if (numericSource(motion.value.source)) outputs.set(path, motion.value.source)
          else outputs.delete(path)
          return motion.value.get()
        }
        if (Array.isArray(input))
          return input.map((item, index) => resolve(item, `${path}.${index}`))
        if (input && typeof input === 'object')
          return Object.fromEntries(
            Object.entries(input).map(([key, item]) => [
              key,
              resolve(item, path ? `${path}.${key}` : key),
            ]),
          )
        return input
      }
      const source = derive(() => {
        const current = { ...runOnUISync(updater) }
        for (const [key, item] of Object.entries(current))
          Reflect.set(current, key, resolve(item, key))
        return current
      })
      const initial = source.get()
      registerAnimatedStyle(initial, source, outputs, observe)
      return initial
    },
    updaterDependencies(updater, deps),
  )
}
type AnimatedProps = {
  style?: StyleProp<NativeStyle>
  animatedProps?: object
  entering?: LayoutAnimationBuilder
  exiting?: LayoutAnimationBuilder
  layout?: LayoutAnimationBuilder
  onLayout?: ViewProps['onLayout']
}
type LayoutAnimationScope = {
  skipEntering: boolean | undefined
  skipExiting: boolean
  parent: RefObject<LayoutAnimationScope> | null
}
const LayoutAnimationContext = createContext<RefObject<LayoutAnimationScope> | null>(null)
export function LayoutAnimationConfig({
  children,
  skipEntering,
  skipExiting,
}: {
  children: ReactNode
  skipEntering?: boolean
  skipExiting?: boolean
}) {
  const parent = useContext(LayoutAnimationContext)
  const scope = useRef<LayoutAnimationScope>({
    skipEntering,
    skipExiting: false,
    parent,
  })
  useEffect(() => {
    if (scope.current.skipEntering !== undefined) scope.current.skipEntering = false
  }, [scope])
  useInsertionEffect(() => {
    scope.current.skipExiting = false
    return () => {
      scope.current.skipExiting = skipExiting === true
    }
  }, [scope, skipExiting])
  return (
    <LayoutAnimationContext.Provider value={scope}>
      {children}
    </LayoutAnimationContext.Provider>
  )
}
function skipLayoutAnimation(
  scope: RefObject<LayoutAnimationScope> | null,
  type: 'skipEntering' | 'skipExiting',
) {
  while (scope) {
    const flag = scope.current[type]
    if (flag || (type === 'skipEntering' && flag === false)) return flag
    scope = scope.current.parent
  }
  return false
}

function assignRef<T>(ref: Ref<T> | undefined, current: T | null): void {
  if (typeof ref === 'function') ref(current)
  else if (ref) ref.current = current
}
export function createAnimatedComponent<P extends object>(
  Component: ComponentType<P>,
): ForwardRefExoticComponent<PropsWithoutRef<P & AnimatedProps> & RefAttributes<unknown>>
export function createAnimatedComponent(Component: ElementType) {
  return forwardRef<unknown, AnimatedProps>(function AnimatedComponent(props, ref) {
    const instance = useRef<PeachInstance | null>(null)
    const layoutScope = useContext(LayoutAnimationContext)
    const layoutEnabled = Boolean(props.layout)
    const layoutFrame = useRef<PeachRect | null>(null)
    const transition = useRef<ReturnType<typeof runLayoutTransition> | null>(null)
    const deferredEntering = useRef<{
      builder: LayoutAnimationBuilder
      stop?: () => void
    } | null>(null)
    const [animatedProps, setAnimatedProps] = useState(props.animatedProps)
    useLayoutEffect(() => {
      const source = props.animatedProps && animatedPropsSources.get(props.animatedProps)
      setAnimatedProps(source?.get() ?? props.animatedProps)
      const core = instance.current?.container.core
      if (!source || !core) return
      source.attach(core)
      const unsubscribe = source.subscribe(() => setAnimatedProps(source.get()))
      return () => {
        unsubscribe()
        source.detach(core)
      }
    }, [props.animatedProps])
    const setHost = useCallback(
      (host: unknown) => {
        const tag = findNodeHandle(host)
        instance.current = tag == null ? null : instanceForTag(tag)
        assignRef(ref, host)
      },
      [ref],
    )
    useLayoutEffect(() => {
      let active = true
      let release = () => {}
      queueMicrotask(() => {
        const host = instance.current
        if (active && host)
          release = attachAnimatedStyleInputs(props.style, host.container.core)
      })
      return () => {
        active = false
        release()
      }
    }, [props.style])
    useLayoutEffect(() => {
      const host = instance.current
      const tag = host && tagForInstance(host)
      if (tag == null) return
      const cleanups = Object.entries(props).flatMap(([name, value]) => {
        const handler = animatedEventHandler(value)
        if (!handler) return []
        handler.registerForEvents(tag, name)
        return [() => handler.unregisterFromEvents(tag, name)]
      })
      return () => {
        for (const cleanup of cleanups) cleanup()
      }
    })
    useLayoutEffect(() => {
      const host = instance.current
      const builder = props.entering
      if (!host || !builder || skipLayoutAnimation(layoutScope, 'skipEntering')) return
      const frame = measureCoreNode(host)
      if (frame) return runLayoutAnimation(host, builder, undefined, frame)
      const pending: NonNullable<typeof deferredEntering.current> = { builder }
      deferredEntering.current = pending
      return () => {
        pending.stop?.()
        deferredEntering.current = null
      }
    }, [])
    useLayoutEffect(() => {
      const host = instance.current
      if (!host) return
      if (props.exiting) {
        registerExitingAnimation(host, props.exiting)
        host.beforeRemove = (remove) =>
          !skipLayoutAnimation(layoutScope, 'skipExiting') &&
          runExitingAnimation(host, remove)
      } else host.beforeRemove = undefined
    }, [layoutScope, props.exiting])
    useLayoutEffect(
      () => () => {
        transition.current?.cancel()
        transition.current = null
        layoutFrame.current = null
      },
      [layoutEnabled],
    )
    const onLayout: ViewProps['onLayout'] = (event) => {
      const frame = event.nativeEvent.layout
      const previous = layoutFrame.current
      const host = instance.current
      const entering = deferredEntering.current
      if (host && entering && !entering.stop) {
        const measured = measureCoreNode(host)
        if (measured)
          entering.stop = runLayoutAnimation(host, entering.builder, undefined, {
            ...measured,
            ...frame,
          })
      }
      if (
        host &&
        props.layout &&
        previous &&
        (previous.x !== frame.x ||
          previous.y !== frame.y ||
          previous.width !== frame.width ||
          previous.height !== frame.height)
      ) {
        const from = transition.current?.frame(Date.now()) ?? previous
        transition.current?.cancel()
        transition.current = runLayoutTransition(host, props.layout, from, frame)
      }
      layoutFrame.current = frame
      props.onLayout?.(event)
    }
    const nativeEvents = Object.fromEntries(
      Object.entries(props)
        .filter(([, value]) => animatedEventHandler(value))
        .map(([name]) => [name, undefined]),
    )
    return (
      <Component
        {...props}
        {...nativeEvents}
        {...animatedProps}
        layout={undefined}
        onLayout={props.layout || props.entering ? onLayout : props.onLayout}
        ref={setHost}
      />
    )
  })
}
let animatedFlatList:
  | ReturnType<typeof createAnimatedComponent<FlatListProps<unknown>>>
  | undefined
const Animated = {
  addWhitelistedNativeProps,
  addWhitelistedUIProps,
  View: createAnimatedComponent(View),
  Text: createAnimatedComponent(Text),
  Image: createAnimatedComponent(NativeImage),
  ScrollView: createAnimatedComponent(ScrollView),
  get FlatList() {
    return (animatedFlatList ??= createAnimatedComponent(FlatList))
  },
  createAnimatedComponent,
}

export default Animated

import { styleField } from '@one/runtime/core/style/schema'
import { measureCoreNode } from '@one/runtime/native/ui-node'
import {
  bindMotion,
  bindStyleValue,
  value,
  MotionProperty,
} from '@one/runtime/value/client'
import { KernelBuilder, KERNEL_OP } from '@one/runtime/value/kernel-client'
import { style, styleRecord } from '@one/runtime/web/client'
import { Commit } from '@one/runtime/web/commit'
import { TransformUnit, type PeachRect } from '@one/runtime/web/coreContract'
import {
  animationDefinition,
  compileAnimation,
  kernelAnimation,
  sampleAnimation,
  withDelay,
  withSpring,
  withTiming,
  type WithTimingConfig,
} from './reanimated-animation'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'
import type { PeachInstance } from '@one/runtime/web/react-client'

export type LayoutAnimation = {
  initialValues: NativeStyle & { originX?: number; originY?: number }
  animations: NativeStyle & { originX?: number; originY?: number }
  callback?: (finished: boolean) => void
}
type LayoutValues = {
  currentOriginX: number
  currentOriginY: number
  currentWidth: number
  currentHeight: number
  targetOriginX: number
  targetOriginY: number
  targetWidth: number
  targetHeight: number
}
export type LayoutAnimationFunction = (values: Partial<LayoutValues>) => LayoutAnimation
export type LayoutAnimationBuilder =
  | { build(): LayoutAnimationFunction }
  | LayoutAnimationFunction
export { Keyframe } from 'react-native-reanimated/src/layoutReanimation/animationBuilder/Keyframe'
export {
  FadeIn,
  FadeOut,
  FadeInUp,
  FadeOutUp,
  FadeInDown,
  FadeOutDown,
} from 'react-native-reanimated/src/layoutReanimation/defaultAnimations/Fade'
export {
  ZoomIn,
  ZoomOut,
} from 'react-native-reanimated/src/layoutReanimation/defaultAnimations/Zoom'
export {
  SlideInLeft,
  SlideOutLeft,
  SlideInRight,
  SlideOutRight,
  SlideInDown,
  SlideOutDown,
} from 'react-native-reanimated/src/layoutReanimation/defaultAnimations/Slide'

type PhysicsSpringConfig = {
  mass?: number
  stiffness?: number
  damping?: number
}

class LayoutPreset {
  private milliseconds = 300
  private delayMs = 0
  private spring: PhysicsSpringConfig | undefined
  private timing: WithTimingConfig = {}
  private callback?: (finished: boolean) => void
  constructor(
    private readonly entering: boolean,
    private readonly effect: 'flip-y' | 'linear',
  ) {}
  duration(ms: number): LayoutPreset {
    const next = this.copy()
    next.milliseconds = ms
    return next
  }
  delay(ms: number): LayoutPreset {
    const next = this.copy()
    next.delayMs = ms
    return next
  }
  springify(): LayoutPreset {
    const next = this.copy()
    next.spring = {}
    return next
  }
  damping(damping: number): LayoutPreset {
    const next = this.copy()
    next.spring = { ...next.spring, damping }
    return next
  }
  stiffness(stiffness: number): LayoutPreset {
    const next = this.copy()
    next.spring = { ...next.spring, stiffness }
    return next
  }
  mass(mass: number): LayoutPreset {
    const next = this.copy()
    next.spring = { ...next.spring, mass }
    return next
  }
  easing(easing: WithTimingConfig['easing']): LayoutPreset {
    const next = this.copy()
    next.timing = { easing }
    return next
  }
  withCallback(callback: (finished: boolean) => void): LayoutPreset {
    const next = this.copy()
    next.callback = callback
    return next
  }
  private copy(): LayoutPreset {
    return Object.assign(new LayoutPreset(this.entering, this.effect), this)
  }
  build(): LayoutAnimationFunction {
    return (values) => {
      const animate = (to: number) => {
        const child = this.spring
          ? withSpring(to, this.spring)
          : withTiming(to, { ...this.timing, duration: this.milliseconds })
        return this.delayMs ? withDelay(this.delayMs, child) : child
      }
      if (this.effect === 'linear') {
        const {
          currentOriginX,
          currentOriginY,
          currentWidth,
          currentHeight,
          targetOriginX,
          targetOriginY,
          targetWidth,
          targetHeight,
        } = values
        return {
          initialValues: {
            originX: currentOriginX,
            originY: currentOriginY,
            width: currentWidth,
            height: currentHeight,
          },
          animations: {
            originX: animate(targetOriginX ?? 0),
            originY: animate(targetOriginY ?? 0),
            width: animate(targetWidth ?? 0),
            height: animate(targetHeight ?? 0),
          },
          callback: this.callback,
        }
      }
      const edgeOn = Math.PI / 2
      const perspective = { perspective: 500 }
      return {
        initialValues: {
          transform: [perspective, { rotateY: this.entering ? edgeOn : 0 }],
        },
        animations: {
          transform: [perspective, { rotateY: animate(this.entering ? 0 : edgeOn) }],
        },
        callback: this.callback,
      }
    }
  }
}
export const FlipInEasyY = new LayoutPreset(true, 'flip-y')
export const FlipOutEasyY = new LayoutPreset(false, 'flip-y')
export const LinearTransition = new LayoutPreset(true, 'linear')

const frameChannels = [
  ['x', 'originX', MotionProperty.layoutX],
  ['y', 'originY', MotionProperty.layoutY],
  ['width', 'width', MotionProperty.layoutWidth],
  ['height', 'height', MotionProperty.layoutHeight],
] as const

export function runLayoutTransition(
  host: PeachInstance,
  builder: LayoutAnimationBuilder,
  previous: PeachRect,
  target: PeachRect,
) {
  const definition = ('build' in builder ? builder.build() : builder)({
    currentOriginX: previous.x,
    currentOriginY: previous.y,
    currentWidth: previous.width,
    currentHeight: previous.height,
    targetOriginX: target.x,
    targetOriginY: target.y,
    targetWidth: target.width,
    targetHeight: target.height,
  })
  const start = Date.now()
  const release: (() => void)[] = []
  const curves = new Map<keyof PeachRect, ReturnType<typeof compileAnimation>>()
  let duration = 0
  for (const [axis, key, property] of frameChannels) {
    const initial = definition.initialValues[key]
    if (typeof initial !== 'number' || initial === target[axis]) continue
    const animation = animationDefinition(definition.animations[key])
    if (!animation || !kernelAnimation(animation))
      throw new Error(`layout transition requires a numeric ${key} animation`)
    const curve = compileAnimation(animation, initial, start)
    if (!curve.duration) continue
    duration = Math.max(duration, curve.duration)
    curves.set(axis, curve)
    // additive keyframes leave the committed layout available for the next update.
    const steps = Math.min(4096, Math.ceil(curve.duration * 0.12))
    const step = curve.duration / steps
    const offsets = Array.from(
      { length: steps + 1 },
      (_, index) => sampleAnimation(curve, start + index * step) - target[axis],
    )
    const kernel = new KernelBuilder()
    const clock = kernel.instruction(KERNEL_OP.input, 0, 0, 0, start)
    const output = kernel.instruction(
      KERNEL_OP.sampledCurve,
      clock,
      kernel.table(offsets),
      offsets.length,
      step,
    )
    const source = value(initial - target[axis])
    source.animate(kernel, output)
    release.push(
      bindStyleValue(host.container.core, host.node, bindMotion(property, source)),
    )
  }
  let ended = false
  const finish = (finished: boolean) => {
    if (ended) return
    ended = true
    for (const detach of release) detach()
    definition.callback?.(finished)
  }
  const timer = setTimeout(() => finish(true), Math.max(0, start + duration - Date.now()))
  return {
    frame(now: number): PeachRect {
      const frame = { ...target }
      if (!ended)
        for (const [axis, curve] of curves) frame[axis] = sampleAnimation(curve, now)
      return frame
    },
    cancel() {
      clearTimeout(timer)
      finish(false)
    },
  }
}
const exits = new WeakMap<PeachInstance, LayoutAnimationBuilder>()
export function registerExitingAnimation(
  host: PeachInstance,
  animation: LayoutAnimationBuilder,
): void {
  exits.set(host, animation)
}
export function runExitingAnimation(host: PeachInstance, remove: () => void): boolean {
  const animation = exits.get(host)
  if (!animation) return false
  exits.delete(host)
  host.beforeRemove = undefined
  const frame = host.parent
    ? __peachCall('uiMeasureLayout', host.node, host.parent.node)
    : null
  if (!frame) throw new Error('exiting layout animation requires a mounted host')
  const existing = host.container.txn
  const txn = existing ?? new Commit(host.container.core, host.container.surface)
  txn.setStyle(
    host.node,
    styleRecord([
      style.ordinal('position', 'absolute'),
      style.point('left', frame.x),
      style.point('top', frame.y),
      style.point('width', frame.width),
      style.point('height', frame.height),
      style.unset('right'),
      style.unset('bottom'),
      style.ordinal('pointerEvents', 'none'),
      style.unset('flex'),
      style.unset('flexGrow'),
      style.unset('flexShrink'),
      style.unset('flexBasis'),
      style.point('margin', 0),
      style.point('marginTop', 0),
      style.point('marginBottom', 0),
      style.point('marginLeft', 0),
      style.point('marginRight', 0),
    ]),
  )
  if (!existing) txn.commit()
  let detach = () => {}
  let ended = false
  const cancel = () => {
    if (ended) return
    ended = true
    host.valueBindings?.delete(-1)
    detach()
  }
  // retained nodes still release their bindings when an ancestor or the root disappears.
  const bindings = (host.valueBindings ??= new Map())
  bindings.set(-1, { source: value(0), unit: undefined, detach: cancel })
  queueMicrotask(() => {
    if (ended) return
    detach = runLayoutAnimation(host, animation, () => {
      cancel()
      remove()
    })
  })
  return true
}

export function runLayoutAnimation(
  host: PeachInstance,
  builder: LayoutAnimationBuilder,
  completed?: () => void,
  frame = measureCoreNode(host),
): () => void {
  const { window } = __peachCall('deviceMetrics')
  const values = frame
    ? {
        windowWidth: window.width,
        windowHeight: window.height,
        currentOriginX: frame.x,
        currentOriginY: frame.y,
        currentWidth: frame.width,
        currentHeight: frame.height,
        currentGlobalOriginX: frame.pageX,
        currentGlobalOriginY: frame.pageY,
        targetOriginX: frame.x,
        targetOriginY: frame.y,
        targetWidth: frame.width,
        targetHeight: frame.height,
        targetGlobalOriginX: frame.pageX,
        targetGlobalOriginY: frame.pageY,
      }
    : {}
  const definition = ('build' in builder ? builder.build() : builder)(values)
  const initialTransform = definition.initialValues.transform
  const perspective: unknown =
    Array.isArray(initialTransform) && initialTransform[0]
      ? Reflect.get(initialTransform[0], 'perspective')
      : undefined
  if (typeof perspective === 'number') {
    const txn = new Commit(host.container.core, host.container.surface)
    txn.setStyle(
      host.node,
      styleRecord([
        {
          field: styleField('transform'),
          unit: TransformUnit.perspective,
          value: [perspective, 0, 0, 0],
        },
      ]),
    )
    txn.commit()
  }
  const release: (() => void)[] = []
  const settle: (() => void)[] = []
  let finished = false
  let duration = 0
  const start = Date.now()
  const play = (
    property: MotionProperty,
    initial: number,
    token: unknown,
    origin = 0,
  ) => {
    const animation = animationDefinition(token)
    if (!animation || !kernelAnimation(animation))
      throw new Error('layout animation requires a numeric animation')
    const compiled = compileAnimation(animation, initial, start, origin)
    const source = value(initial - origin)
    source.animate(compiled.kernel, compiled.output)
    settle.push(() => {
      source.stopAnimation()
      source.set(compiled.target)
    })
    release.push(
      bindStyleValue(host.container.core, host.node, bindMotion(property, source)),
    )
    duration = Math.max(duration, compiled.duration)
  }
  const properties: Record<string, readonly MotionProperty[]> = {
    opacity: [MotionProperty.opacity],
    translateX: [MotionProperty.translateX],
    translateY: [MotionProperty.translateY],
    translateZ: [MotionProperty.translateZ],
    scale: [MotionProperty.scaleX, MotionProperty.scaleY],
    scaleX: [MotionProperty.scaleX],
    scaleY: [MotionProperty.scaleY],
    scaleZ: [MotionProperty.scaleZ],
    rotateX: [MotionProperty.rotateX],
    rotateY: [MotionProperty.rotateY],
    rotate: [MotionProperty.rotateZ],
    rotateZ: [MotionProperty.rotateZ],
  }
  for (const [key, token] of Object.entries(definition.animations)) {
    if (key === 'transform' && Array.isArray(token)) {
      const initial = definition.initialValues.transform
      for (const [index, transform] of token.entries())
        for (const [name, animation] of Object.entries(transform)) {
          const from: unknown =
            Array.isArray(initial) && initial[index]
              ? Reflect.get(initial[index], name)
              : name.startsWith('scale')
                ? 1
                : 0
          if (typeof from !== 'number')
            throw new Error('layout motion requires numeric transforms')
          for (const property of properties[name] ?? []) play(property, from, animation)
        }
    } else {
      const initial: unknown = Reflect.get(definition.initialValues, key)
      if (typeof initial !== 'number')
        throw new Error(`layout motion requires numeric ${key}`)
      if (frame && (key === 'originX' || key === 'originY')) {
        const horizontal = key === 'originX'
        play(
          horizontal ? MotionProperty.layoutX : MotionProperty.layoutY,
          initial,
          token,
          horizontal ? frame.x : frame.y,
        )
        continue
      }
      const property = properties[key]?.[0]
      if (!property) throw new Error(`unsupported layout motion property ${key}`)
      play(property, initial, token)
    }
  }
  const timer = setTimeout(
    () => {
      finished = true
      for (const stop of settle) stop()
      definition.callback?.(true)
      completed?.()
    },
    Math.max(0, start + duration - Date.now()),
  )
  return () => {
    clearTimeout(timer)
    for (const detach of release) detach()
    if (!finished) definition.callback?.(false)
  }
}

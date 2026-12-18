import { useLayoutEffect, useMemo } from 'react'
import { Gesture, GestureBuilder } from './gesture-handler'
import {
  isGestureSharedValue,
  maybeUnpackValue,
  type GestureSharedValue,
} from './gesture-handler-values'
export * from './gesture-handler'

type Dynamic<T> = T | GestureSharedValue<T>
type Offsets = Dynamic<number | readonly [Dynamic<number>, Dynamic<number>]>
function offsets(value: Offsets): number | readonly [number, number] {
  const range = maybeUnpackValue(value)
  return typeof range === 'number'
    ? range
    : [maybeUnpackValue(range[0]), maybeUnpackValue(range[1])]
}
type Callback = Parameters<GestureBuilder['onStart']>[0]
type TouchCallback = Parameters<GestureBuilder['onTouchesDown']>[0]
type Factory = () => GestureBuilder
type Config = {
  manualActivation?: Dynamic<boolean>
  activateAfterLongPress?: Dynamic<number>
  shouldActivateOnStart?: Dynamic<boolean>
  disallowInterruption?: Dynamic<boolean>
  onTouchesDown?: TouchCallback
  onTouchesMove?: TouchCallback
  onTouchesUp?: TouchCallback
  onTouchesCancel?: TouchCallback
  enabled?: Dynamic<boolean>
  shouldCancelWhenOutside?: Dynamic<boolean>
  cancelsTouchesInView?: Dynamic<boolean>
  hitSlop?: Parameters<GestureBuilder['hitSlop']>[0]
  simultaneousWith?: GestureBuilder | GestureBuilder[]
  requireToFail?: GestureBuilder | GestureBuilder[]
  block?: GestureBuilder | GestureBuilder[]
  onBegin?: Callback
  onActivate?: Callback
  onUpdate?: Callback
  onDeactivate?: Callback
  onFinalize?: Callback
  minDistance?: Dynamic<number>
  minPointers?: Dynamic<number>
  maxPointers?: Dynamic<number>
  averageTouches?: Dynamic<boolean>
  activeOffsetX?: Offsets
  activeOffsetY?: Offsets
  failOffsetX?: Offsets
  failOffsetY?: Offsets
  maxDistance?: Dynamic<number>
  maxDuration?: Dynamic<number>
  maxDelay?: Dynamic<number>
  numberOfTaps?: Dynamic<number>
  enableTrackpadTwoFingerGesture?: boolean
}
let nextListener = 1
function allocateListener() {
  return nextListener++
}
function configure(builder: GestureBuilder, config: Config, create: Factory) {
  const next = create()
  if (config.manualActivation !== undefined)
    next.manualActivation(maybeUnpackValue(config.manualActivation))
  if (config.activateAfterLongPress !== undefined)
    next.activateAfterLongPress(maybeUnpackValue(config.activateAfterLongPress))
  if (config.shouldActivateOnStart !== undefined)
    next.shouldActivateOnStart(maybeUnpackValue(config.shouldActivateOnStart))
  if (config.disallowInterruption !== undefined)
    next.disallowInterruption(maybeUnpackValue(config.disallowInterruption))
  if (config.enabled !== undefined) next.enabled(maybeUnpackValue(config.enabled))
  if (config.shouldCancelWhenOutside !== undefined)
    next.shouldCancelWhenOutside(maybeUnpackValue(config.shouldCancelWhenOutside))
  if (config.cancelsTouchesInView !== undefined)
    next.cancelsTouchesInView(maybeUnpackValue(config.cancelsTouchesInView))
  if (config.hitSlop !== undefined) next.hitSlop(config.hitSlop)
  if (config.minDistance !== undefined)
    next.minDistance(maybeUnpackValue(config.minDistance))
  if (config.minPointers !== undefined)
    next.minPointers(maybeUnpackValue(config.minPointers))
  if (config.maxPointers !== undefined)
    next.maxPointers(maybeUnpackValue(config.maxPointers))
  if (config.averageTouches !== undefined)
    next.averageTouches(maybeUnpackValue(config.averageTouches))
  if (config.activeOffsetX !== undefined)
    next.activeOffsetX(offsets(config.activeOffsetX))
  if (config.activeOffsetY !== undefined)
    next.activeOffsetY(offsets(config.activeOffsetY))
  if (config.failOffsetX !== undefined) next.failOffsetX(offsets(config.failOffsetX))
  if (config.failOffsetY !== undefined) next.failOffsetY(offsets(config.failOffsetY))
  if (config.maxDistance !== undefined)
    next.maxDistance(maybeUnpackValue(config.maxDistance))
  if (config.maxDuration !== undefined)
    next.maxDuration(maybeUnpackValue(config.maxDuration))
  if (config.maxDelay !== undefined) next.maxDelay(maybeUnpackValue(config.maxDelay))
  if (config.numberOfTaps !== undefined)
    next.numberOfTaps(maybeUnpackValue(config.numberOfTaps))
  const relations = (value: GestureBuilder | GestureBuilder[] | undefined) =>
    value === undefined ? [] : Array.isArray(value) ? value : [value]
  next.simultaneousWithExternalGesture(...relations(config.simultaneousWith))
  next.requireExternalGestureToFail(...relations(config.requireToFail))
  next.blocksExternalGesture(...relations(config.block))
  builder.descriptor = next.descriptor
  builder.relations = next.relations
  builder.touches = {
    0: config.onTouchesDown,
    1: config.onTouchesMove,
    2: config.onTouchesUp,
    3: config.onTouchesCancel,
  }
  builder.callbacks = {
    begin: config.onBegin,
    start: config.onActivate,
    update: config.onUpdate,
    end: config.onDeactivate,
    finalize: config.onFinalize,
  }
}
function useGesture(config: Config, create: Factory) {
  const builder = useMemo(() => create(), [create])
  configure(builder, config, create)
  useLayoutEffect(() => {
    const subscriptions: { value: GestureSharedValue<unknown>; id: number }[] = []
    const observe = (value: unknown) => {
      if (Array.isArray(value)) {
        for (const member of value) observe(member)
        return
      }
      if (!isGestureSharedValue(value)) return
      const id = allocateListener()
      value.addListener(id, () => {
        configure(builder, config, create)
        builder.changed()
      })
      subscriptions.push({ value, id })
    }
    for (const value of Object.values(config)) observe(value)
    return () => {
      for (const { value, id } of subscriptions) value.removeListener(id)
    }
  }, [builder, config, create])
  return builder
}
export function usePanGesture(config: Config = {}) {
  return useGesture(config, Gesture.Pan)
}
export function useTapGesture(config: Config = {}) {
  return useGesture(config, Gesture.Tap)
}
export function useNativeGesture(config: Config = {}) {
  return useGesture(config, Gesture.Native)
}
export function usePinchGesture(config: Config = {}) {
  return useGesture(config, Gesture.Pinch)
}
export const useSimultaneousGestures = Gesture.Simultaneous
export const useExclusiveGestures = Gesture.Exclusive
export const useCompetingGestures = Gesture.Race

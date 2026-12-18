import { onGesturePointers } from '@one/runtime/native/gesture-pointers'
import { NativeView } from '@one/runtime/react-native/native-view'
import { Commit } from '@one/runtime/web/commit'
import {
  GestureState,
  RecognizerKind,
  RecognizerFlag,
  Toggle,
  PanField,
  TapField,
  LongPressField,
  FlingField,
  type PeachGestureEvent,
  type PeachRecognizer,
  type PointerPhase,
  type RecognizerDesc,
} from '@one/runtime/web/coreContract'
import {
  commitHostMutation,
  findHostInstance,
  type PeachInstance,
} from '@one/runtime/web/react-client'
import {
  Component,
  Children,
  type ReactElement,
  type ReactNode,
  type RefObject,
} from 'react'
import {
  gesture,
  mountGestures,
  type GesturePlan,
  type GestureBinding,
} from '../../../one-v3/src/platform/gesture/gestures'
import type { GesturePointer } from '../../../one-v3/src/platform/gesture/gestureContract'
import type { ViewProps } from '@one/runtime/react-native/View'

type Event = PeachGestureEvent & {
  handlerTag: number
  scaleChange: number
  canceled: boolean
  absoluteX: number
  absoluteY: number
  numberOfPointers: number
  duration: number
  changeX: number
  changeY: number
  velocity: number
}
type Touch = { id: number; x: number; y: number; absoluteX: number; absoluteY: number }
type TouchEvent = {
  handlerTag: number
  allTouches: Touch[]
  changedTouches: Touch[]
  numberOfTouches: number
  eventType: number
  state: GestureState
}
type Manager = { begin(): void; activate(): void; fail(): void; end(): void }
type Callback = (event: Event, success: boolean) => void
type TouchCallback = (event: TouchEvent, manager: Manager) => void
type Plan =
  | GestureBuilder
  | { kind: 'simultaneous' | 'exclusive' | 'race'; members: Plan[] }
const listeners = new Map<
  PeachRecognizer,
  { builder: GestureBuilder; node: PeachInstance }
>()

export class GestureBuilder {
  readonly changes = new Set<() => void>()
  changed() {
    for (const update of this.changes) update()
  }
  descriptor: RecognizerDesc
  callbacks: {
    begin?: Callback
    start?: Callback
    update?: Callback
    change?: Callback
    end?: Callback
    finalize?: Callback
  } = {}
  touches: Partial<Record<number, TouchCallback>> = {}
  relations: {
    requireToFail: GestureBuilder[]
    simultaneousWith: GestureBuilder[]
    blocks: GestureBuilder[]
  } = {
    requireToFail: [],
    simultaneousWith: [],
    blocks: [],
  }
  ref?: RefObject<GestureBuilder | null | undefined>
  withRef(ref: RefObject<GestureBuilder | null | undefined>) {
    this.ref = ref
    return this
  }
  handle: PeachRecognizer = 0
  pointerCount = 0
  previous: Event | null = null
  constructor(plan: GesturePlan) {
    if (plan.kind !== 'recognizer')
      throw new Error('a gesture builder requires a recognizer')
    this.descriptor = plan.descriptor
  }
  enabled(value: boolean) {
    return this.flag(RecognizerFlag.disabled, !value)
  }
  shouldCancelWhenOutside(value: boolean) {
    return this.flag(RecognizerFlag.cancelsWhenOutside, value)
  }
  manualActivation(value: boolean) {
    return this.flag(RecognizerFlag.manualActivation, value)
  }
  averageTouches(value: boolean) {
    return this.flag(RecognizerFlag.avgTouches, value)
  }
  shouldActivateOnStart(value: boolean) {
    return this.flag(RecognizerFlag.activateOnStart, value)
  }
  disallowInterruption(value: boolean) {
    return this.flag(RecognizerFlag.disallowInterruption, value)
  }
  cancelsTouchesInView(value: boolean) {
    this.descriptor.cancelsTouchesInView = value ? Toggle.on : Toggle.off
    return this
  }
  runOnJS(_value: boolean) {
    return this
  }
  hitSlop(value: number | Partial<NonNullable<RecognizerDesc['hitSlop']>>) {
    this.descriptor.hitSlop =
      typeof value === 'number'
        ? {
            top: value,
            left: value,
            right: value,
            bottom: value,
            width: NaN,
            height: NaN,
          }
        : {
            top: NaN,
            left: NaN,
            right: NaN,
            bottom: NaN,
            width: NaN,
            height: NaN,
            ...value,
          }
    return this.flag(RecognizerFlag.hitSlop, true)
  }
  private flag(flag: number, value: boolean) {
    this.descriptor.flags = value
      ? (this.descriptor.flags ?? 0) | flag
      : (this.descriptor.flags ?? 0) & ~flag
    return this
  }
  private pan<K extends keyof typeof PanField>(
    field: K,
    value: NonNullable<RecognizerDesc['pan']>[K],
  ) {
    this.descriptor.pan = {
      ...this.descriptor.pan,
      [field]: value,
      set: (this.descriptor.pan?.set ?? 0) | PanField[field],
    }
    return this
  }
  private tap<K extends keyof typeof TapField>(field: K, value: number) {
    this.descriptor.tap = {
      ...this.descriptor.tap,
      [field]: value,
      set: (this.descriptor.tap?.set ?? 0) | TapField[field],
    }
    return this
  }
  minDistance(value: number) {
    return this.pan('minDist', value)
  }
  minPointers(value: number) {
    return this.descriptor.kind === RecognizerKind.tap
      ? this.tap('minPointers', value)
      : this.pan('minPointers', value)
  }
  maxPointers(value: number) {
    return this.pan('maxPointers', value)
  }
  minVelocity(value: number) {
    return this.pan('minVelocity', value)
  }
  minVelocityX(value: number) {
    return this.pan('minVelocityX', value)
  }
  minVelocityY(value: number) {
    return this.pan('minVelocityY', value)
  }
  activateAfterLongPress(value: number) {
    return this.pan('activateAfterLongPressMs', value)
  }
  activeOffsetX(value: number | readonly [number, number]) {
    return this.pan('activeOffsetX', offset(value))
  }
  activeOffsetY(value: number | readonly [number, number]) {
    return this.pan('activeOffsetY', offset(value))
  }
  failOffsetX(value: number | readonly [number, number]) {
    return this.pan('failOffsetX', offset(value))
  }
  failOffsetY(value: number | readonly [number, number]) {
    return this.pan('failOffsetY', offset(value))
  }
  numberOfTaps(value: number) {
    return this.tap('taps', value)
  }
  maxDistance(value: number) {
    if (this.descriptor.longPress) {
      this.descriptor.longPress = {
        ...this.descriptor.longPress,
        maxDist: value,
        set: (this.descriptor.longPress.set ?? 0) | LongPressField.maxDist,
      }
      return this
    }
    return this.tap('maxDist', value)
  }
  maxDuration(value: number) {
    return this.tap('maxDurationMs', value)
  }
  maxDelay(value: number) {
    return this.tap('maxDelayMs', value)
  }
  maxDeltaX(value: number) {
    return this.tap('maxDeltaX', value)
  }
  maxDeltaY(value: number) {
    return this.tap('maxDeltaY', value)
  }
  minDuration(value: number) {
    this.descriptor.longPress = {
      ...this.descriptor.longPress,
      minDurationMs: value,
      set: (this.descriptor.longPress?.set ?? 0) | LongPressField.minDurationMs,
    }
    return this
  }
  numberOfPointers(value: number) {
    if (this.descriptor.kind === RecognizerKind.fling)
      this.descriptor.fling = {
        ...this.descriptor.fling,
        pointers: value,
        set: (this.descriptor.fling?.set ?? 0) | FlingField.pointers,
      }
    else
      this.descriptor.longPress = {
        ...this.descriptor.longPress,
        pointers: value,
        set: (this.descriptor.longPress?.set ?? 0) | LongPressField.pointers,
      }
    return this
  }
  direction(value: number) {
    this.descriptor.fling = {
      ...this.descriptor.fling,
      direction: value,
      set: (this.descriptor.fling?.set ?? 0) | FlingField.direction,
    }
    return this
  }
  onBegin(callback: Callback) {
    this.callbacks.begin = callback
    return this
  }
  onStart(callback: Callback) {
    this.callbacks.start = callback
    return this
  }
  onUpdate(callback: Callback) {
    this.callbacks.update = callback
    return this
  }
  onChange(callback: Callback) {
    this.callbacks.change = callback
    return this
  }
  onEnd(callback: Callback) {
    this.callbacks.end = callback
    return this
  }
  onFinalize(callback: Callback) {
    this.callbacks.finalize = callback
    return this
  }
  onTouchesDown(callback: TouchCallback) {
    this.touches[0] = callback
    return this
  }
  onTouchesMove(callback: TouchCallback) {
    this.touches[1] = callback
    return this
  }
  onTouchesUp(callback: TouchCallback) {
    this.touches[2] = callback
    return this
  }
  onTouchesCancelled(callback: TouchCallback) {
    this.touches[3] = callback
    return this
  }
  simultaneousWithExternalGesture(...values: GestureBuilder[]) {
    this.relations.simultaneousWith.push(...values)
    return this
  }
  requireExternalGestureToFail(...values: GestureBuilder[]) {
    this.relations.requireToFail.push(...values)
    return this
  }
  blocksExternalGesture(...values: GestureBuilder[]) {
    this.relations.blocks.push(...values)
    return this
  }
}

function offset(value: number | readonly [number, number]): readonly [number, number] {
  return typeof value === 'number'
    ? value < 0
      ? [value, Infinity]
      : [-Infinity, value]
    : value
}

export const Gesture = {
  Pan: () => new GestureBuilder(gesture.pan()),
  Tap: () => new GestureBuilder(gesture.tap()),
  LongPress: () => new GestureBuilder(gesture.longPress()),
  Pinch: () => new GestureBuilder(gesture.pinch()),
  Rotation: () => new GestureBuilder(gesture.rotation()),
  Fling: () => new GestureBuilder(gesture.fling()),
  // rngh's manual recognizer can stay pending after the last touch lifts.
  Manual: () => new GestureBuilder(gesture.manual({ delaysTouchesEnded: false })),
  Native: () => new GestureBuilder(gesture.nativeView()),
  Hover: () => new GestureBuilder(gesture.hover()),
  Simultaneous: (...members: Plan[]): Plan => ({ kind: 'simultaneous', members }),
  Exclusive: (...members: Plan[]): Plan => ({ kind: 'exclusive', members }),
  Race: (...members: Plan[]): Plan => ({ kind: 'race', members }),
}
export const State = {
  UNDETERMINED: 0,
  FAILED: 1,
  BEGAN: 2,
  CANCELLED: 3,
  ACTIVE: 4,
  END: 5,
}
export const Directions = { RIGHT: 1, LEFT: 2, UP: 4, DOWN: 8 }

declare global {
  var peachGestureEvent: (handle: string, event: PeachGestureEvent) => void
}
globalThis.peachGestureEvent = (handle, input) => {
  const entry = listeners.get(Number(handle))
  if (!entry) return
  const { builder, node } = entry
  const event: Event = {
    ...input,
    node: node.node,
    recognizer: Number(handle),
    handlerTag: Number(handle),
    scaleChange: input.scale / (builder.previous?.scale || 1),
    canceled:
      input.state === GestureState.cancelled || input.state === GestureState.failed,
    absoluteX: input.surfaceX,
    absoluteY: input.surfaceY,
    numberOfPointers: input.pointers,
    duration: input.durationMs,
    velocity: input.velocityX,
    changeX: input.translationX - (builder.previous?.translationX ?? 0),
    changeY: input.translationY - (builder.previous?.translationY ?? 0),
  }
  const { callbacks } = builder
  const changed = input.state !== input.oldState
  if (changed && input.state === GestureState.began) {
    builder.previous = null
    callbacks.begin?.(event, true)
  }
  if (changed && input.state === GestureState.active) callbacks.start?.(event, true)
  if (!changed && input.state === GestureState.active) {
    callbacks.update?.(event, true)
    callbacks.change?.(event, true)
  }
  if (
    changed &&
    (input.state === GestureState.ended ||
      input.state === GestureState.failed ||
      input.state === GestureState.cancelled)
  ) {
    if (input.oldState === GestureState.active)
      callbacks.end?.(event, input.state === GestureState.ended)
    callbacks.finalize?.(event, input.state === GestureState.ended)
  }
  builder.previous = event
}
function deliverPointers(
  entry: { builder: GestureBuilder; node: PeachInstance },
  phase: PointerPhase,
  points: readonly GesturePointer[],
) {
  const callback = entry.builder.touches[phase]
  if (!callback) return
  const handle = entry.builder.handle
  const touches = points.map((point) => ({
    id: point.pointer,
    x: point.x,
    y: point.y,
    absoluteX: point.surfaceX,
    absoluteY: point.surfaceY,
  }))
  const changedTouches = touches.filter((_, index) => !points[index]!.stationary)
  const allTouches = touches.filter((_, index) => phase < 2 || points[index]!.stationary)
  entry.builder.pointerCount = allTouches.length
  const event = {
    handlerTag: handle,
    allTouches,
    changedTouches,
    numberOfTouches: allTouches.length,
    eventType: phase + 1,
    state: entry.builder.previous?.state ?? GestureState.possible,
  }
  const manager = {
    begin: () => setState(handle, GestureState.began),
    activate: () => GestureStateManager.activate(handle),
    fail: () => GestureStateManager.fail(handle),
    end: () => GestureStateManager.deactivate(handle),
  }
  callback(event, manager)
}

function setState(handle: PeachRecognizer, state: GestureState) {
  const entry = listeners.get(handle)
  if (entry)
    entry.node.container.core.setRecognizerState(
      handle,
      state,
      entry.builder.pointerCount,
    )
}

export const GestureStateManager = {
  activate: (handle: PeachRecognizer) => setState(handle, GestureState.active),
  fail: (handle: PeachRecognizer) => setState(handle, GestureState.failed),
  deactivate: (handle: PeachRecognizer) => setState(handle, GestureState.ended),
}

function describeGesture(gesture: Plan) {
  const builders: GestureBuilder[] = []
  const shape: (string | number)[] = []
  const describe = (value: Plan): GesturePlan => {
    if (value instanceof GestureBuilder) {
      builders.push(value)
      shape.push(value.descriptor.kind)
      return { kind: 'recognizer', descriptor: value.descriptor }
    }
    if (!value.members.length) throw new Error('a gesture composition requires members')
    shape.push(value.kind)
    const [first, ...rest] = value.members.map(describe)
    shape.push('end')
    return { kind: value.kind, members: [first!, ...rest] }
  }
  return { declaration: describe(gesture), builders, shape: shape.join(',') }
}

export class GestureDetector extends Component<{
  gesture: Plan
  children: ReactElement
  touchAction?: string
}> {
  private static detectors = new Set<GestureDetector>()
  private static pending = false
  private static scheduleRelations() {
    if (this.pending) return
    this.pending = true
    queueMicrotask(() => {
      this.pending = false
      for (const detector of this.detectors)
        if (
          detector.mounted?.builders.some((builder) =>
            Object.values(builder.relations).some((values) => values.length),
          )
        )
          detector.configure()
    })
  }
  private mounted: {
    node: PeachInstance
    binding: GestureBinding
    builders: GestureBuilder[]
    shape: string
    releases: (() => void)[]
  } | null = null
  private signature = ''
  private updateConfiguration = () => this.configure()
  componentDidMount() {
    this.attach(describeGesture(this.props.gesture))
  }
  componentDidUpdate(previous: Readonly<{ gesture: Plan; children: ReactElement }>) {
    const mounted = this.mounted
    if (!mounted || mounted.node !== findHostInstance(this)) {
      this.detach()
      this.attach(describeGesture(this.props.gesture))
    } else if (previous.gesture !== this.props.gesture) {
      const next = describeGesture(this.props.gesture)
      if (mounted.shape !== next.shape) {
        this.detach()
        this.attach(next)
        return
      }
      // the same recognizer tree on the same view keeps its native handles and
      // any gesture in progress, as gesture-handler does when callbacks change.
      const events = mounted.builders.map((builder) => builder.previous)
      this.unbind()
      mounted.builders = next.builders
      this.bind(events)
      this.configure()
      GestureDetector.scheduleRelations()
    } else if (
      this.signature !==
      JSON.stringify(mounted.builders.map((builder) => builder.descriptor))
    )
      this.configure()
  }
  componentWillUnmount() {
    this.detach()
  }
  private attach({ declaration, builders, shape }: ReturnType<typeof describeGesture>) {
    const node = findHostInstance(this)
    if (!node) throw new Error('GestureDetector requires a mounted native child')
    const txn = new Commit(node.container.core, node.container.surface)
    const binding = mountGestures(txn, node.node, declaration)
    txn.commit()
    binding.resolveHandles((handle) => txn.recognizer(handle))
    this.mounted = { node, binding, builders, shape, releases: [] }
    this.bind([])
    GestureDetector.detectors.add(this)
    GestureDetector.scheduleRelations()
  }
  private bind(events: readonly (Event | null)[]) {
    const mounted = this.mounted!
    const { node, binding, builders } = mounted
    mounted.releases = builders.map((builder, index) => {
      builder.handle = binding.handles[index]!
      builder.previous = events[index] ?? null
      const entry = { builder, node }
      listeners.set(builder.handle, entry)
      if (builder.ref) builder.ref.current = builder
      builder.changes.add(this.updateConfiguration)
      return onGesturePointers(node.container.core, builder.handle, (phase, points) =>
        deliverPointers(entry, phase, points),
      )
    })
    this.signature = JSON.stringify(builders.map((builder) => builder.descriptor))
  }
  private unbind() {
    const { builders, releases } = this.mounted!
    for (const release of releases) release()
    for (const builder of builders) {
      builder.changes.delete(this.updateConfiguration)
      listeners.delete(builder.handle)
      builder.handle = 0
    }
  }
  private configure() {
    if (!this.mounted) return
    const { node, binding, builders } = this.mounted
    const txn = new Commit(node.container.core, node.container.surface)
    binding.update(txn, (handle, descriptor) => {
      const builder = builders.find((value) => value.handle === handle)!
      const handles = (values: GestureBuilder[]) =>
        values.map((value) => value.handle).filter((value) => value !== 0)
      return {
        ...builder.descriptor,
        groups: descriptor.groups,
        requireToFail: handles(builder.relations.requireToFail),
        simultaneousWith: handles(builder.relations.simultaneousWith),
        blocks: handles(builder.relations.blocks),
      }
    })
    txn.commit()
    this.signature = JSON.stringify(builders.map((builder) => builder.descriptor))
  }
  private detach() {
    if (!this.mounted) return
    const { node, binding } = this.mounted
    GestureDetector.detectors.delete(this)
    this.unbind()
    if (node.container.nodes.get(node.node) === node)
      commitHostMutation(node, (txn) => binding.remove(txn))
    this.mounted = null
  }
  render(): ReactNode {
    return Children.only(this.props.children)
  }
}

export function GestureHandlerRootView({ style, ...props }: ViewProps) {
  return <NativeView {...props} style={[{ flex: 1 }, style]} />
}
export { ScrollView } from './scroll-view'
export {
  TouchableOpacity,
  TouchableHighlight,
  TouchableWithoutFeedback,
  TouchableNativeFeedback,
  Pressable,
} from './gesture-adapters'
export { default as FlatList } from 'react-native/Libraries/Lists/FlatList'

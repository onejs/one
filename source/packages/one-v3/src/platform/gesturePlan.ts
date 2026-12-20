import { useCallback, useLayoutEffect, useRef } from 'react'
import { GestureState, RecognizerFlag, RecognizerKind } from './gesture/codes'
import { gesture as declare } from './gesture/gestures'
import type { GestureSource, PeachGestureEvent } from './gesture/gestureContract'
export type { GestureSource } from './gesture/gestureContract'
import type {
  Gesture as Declaration,
  GestureOptions as CoreOptions,
  GesturePlan as DeclarationPlan,
  TapOptions,
  LongPressOptions,
  PanOptions,
  TwoTouchOptions,
  FlingOptions,
  NativeViewOptions,
} from './gesture/gestureTypes'

export type Point = { x: number; y: number }

export type GestureEvent = {
  // position in the element, and in the window
  x: number
  y: number
  windowX: number
  windowY: number
  translation: Point
  // change in translation since the previous event
  delta: Point
  velocity: Point
  focal: Point
  scale: number
  // radians
  rotation: number
  pointers: number
  inside: boolean
  source: GestureSource
  durationMs: number
}

export type Pointer = {
  id: number
  x: number
  y: number
  windowX: number
  windowY: number
}

export type PointerBatch = {
  phase: 'down' | 'move' | 'up' | 'cancel'
  // every contact this gesture holds after the batch
  pointers: Pointer[]
  // the contacts that went down, moved or lifted in this batch
  changed: Pointer[]
}

export type ScrollGestureTarget = {
  readonly kind: 'gesture-scroll'
}

const scrollTarget: ScrollGestureTarget = Object.freeze({ kind: 'gesture-scroll' })

export type GestureScroll = {
  readonly offset: Point
  hold(offset?: Partial<Point>): void
  release(): void
}

export type GestureControl = {
  activate(): void
  fail(): void
  end(): void
  scroll(axis: 'x' | 'y'): GestureScroll | null
}

type GestureHandlers = {
  // fingers are down and the gesture is tracking them
  onBegin?(event: GestureEvent): void
  // the gesture won and is active
  onStart?(event: GestureEvent): void
  onChange?(event: GestureEvent): void
  // the active gesture finished; success is false when it was cancelled
  onEnd?(event: GestureEvent, success: boolean): void
  // the gesture is over, whether or not it ever activated
  onFinalize?(event: GestureEvent, success: boolean): void
  // every pointer batch; with manual activation the gesture waits for control
  onPointers?(batch: PointerBatch, control: GestureControl): void
  // pointer batches while the recognizer is still deciding whether to start
  onPointersBeforeStart?(batch: PointerBatch, control: GestureControl): void
}

export const gestureOutputKeys = [
  'translationX',
  'translationY',
  'velocityX',
  'velocityY',
  'scale',
  'rotation',
  'focalX',
  'focalY',
  'state',
] as const
type GestureOutput = { sampleGesture(value: number): void }
export type GestureOutputs = Partial<
  Record<(typeof gestureOutputKeys)[number], GestureOutput>
>
export type GestureWheelEvent = {
  x: number
  y: number
  windowX: number
  windowY: number
  deltaX: number
  deltaY: number
  axisLock: 'x' | null
  shiftKey: boolean
  altKey: boolean
  preventDefault(): void
}

export type WheelPanOptions = {
  lockHorizontal?: boolean
  shouldConsume?: (event: GestureWheelEvent) => boolean
}

type Range = readonly [lower: number | undefined, upper: number | undefined]
type ChangeThresholds = { translationX?: Range; translationY?: Range }
type GestureOptions = GestureHandlers & {
  outputs?: GestureOutputs
  changeThresholds?: ChangeThresholds
  wheel?: boolean | WheelPanOptions
  simultaneousWith?: readonly [ScrollGestureTarget]
}

type CommonOptions = Omit<
  CoreOptions,
  'onEvent' | 'requireToFail' | 'simultaneousWith' | 'blocks'
> &
  Omit<GestureOptions, 'wheel'>

export type Gesture = {
  readonly kind: 'gesture'
  readonly declaration: Declaration
  readonly handlers: GestureHandlers
  readonly outputs?: GestureOutputs
  readonly changeThresholds?: ChangeThresholds
  readonly wheel?: boolean | WheelPanOptions
  readonly custom?: CustomGesture
}
export type GestureGroup = {
  readonly kind: 'simultaneous' | 'exclusive' | 'race'
  readonly members: readonly [GesturePlan, ...GesturePlan[]]
}
export type GesturePlan = Gesture | GestureGroup

type CustomInput = {
  // resolves with the next pointer batch this gesture receives
  next(): Promise<PointerBatch>
} & GestureControl
type CustomGesture = (input: CustomInput) => Promise<void>

type Options<T> = Omit<T, 'onEvent' | 'requireToFail' | 'simultaneousWith' | 'blocks'> &
  Omit<GestureOptions, 'wheel'>

// handlers stay in js; the rest of the options is the core declaration's
function split<O extends GestureOptions>(
  options: O,
): { config: Omit<O, keyof GestureOptions>; callbacks: GestureOptions } {
  const {
    onBegin,
    onStart,
    onChange,
    onEnd,
    onFinalize,
    onPointers,
    onPointersBeforeStart,
    outputs,
    changeThresholds,
    wheel,
    simultaneousWith,
    ...config
  } = options
  return {
    config,
    callbacks: {
      onBegin,
      onStart,
      onChange,
      onEnd,
      onFinalize,
      onPointers,
      onPointersBeforeStart,
      outputs,
      changeThresholds,
      wheel,
      simultaneousWith,
    },
  }
}

function gesture(
  declaration: Declaration,
  { outputs, changeThresholds, wheel, simultaneousWith, ...handlers }: GestureOptions,
  custom?: CustomGesture,
): Gesture {
  const kind = declaration.descriptor.kind
  const wheelEnabled =
    (kind === RecognizerKind.pan && !!wheel) ||
    (kind === RecognizerKind.pinch && wheel !== false)
  const simultaneousWithScroll =
    simultaneousWith?.some((target) => target.kind === 'gesture-scroll') ?? false
  const extraFlags =
    (wheelEnabled ? RecognizerFlag.wheel : 0) |
    (simultaneousWithScroll ? RecognizerFlag.simultaneousWithScroll : 0)
  const resolvedDeclaration = extraFlags
    ? {
        ...declaration,
        descriptor: {
          ...declaration.descriptor,
          flags: (declaration.descriptor.flags ?? 0) | extraFlags,
        },
      }
    : declaration
  return {
    kind: 'gesture',
    declaration: resolvedDeclaration,
    handlers,
    custom,
    outputs,
    changeThresholds,
    wheel,
  }
}

export function flatten(plan: GesturePlan, into: Gesture[] = []): Gesture[] {
  if (plan.kind === 'gesture') into.push(plan)
  else for (const member of plan.members) flatten(member, into)
  return into
}

export function declarations(plan: GesturePlan): DeclarationPlan {
  if (plan.kind === 'gesture') return plan.declaration
  const [first, ...rest] = plan.members.map(declarations)
  return { kind: plan.kind, members: [first!, ...rest] }
}

const outputIds = new WeakMap<GestureOutput, number>()
let nextOutputId = 0
function outputId(output?: GestureOutput) {
  if (!output) return 0
  const id = outputIds.get(output)
  if (id !== undefined) return id
  outputIds.set(output, ++nextOutputId)
  return nextOutputId
}
function signature(plan: GesturePlan): string {
  return JSON.stringify(
    plan.kind === 'gesture'
      ? [
          plan.declaration.descriptor,
          !!plan.custom,
          !!plan.handlers.onChange,
          !!plan.handlers.onPointers,
          !!plan.handlers.onPointersBeforeStart,
          plan.wheel === undefined ? undefined : Boolean(plan.wheel),
          plan.changeThresholds,
          plan.outputs && gestureOutputKeys.map((key) => outputId(plan.outputs?.[key])),
        ]
      : [plan.kind, ...plan.members.map(signature)],
    (_, value) => (typeof value === 'bigint' ? String(value) : value),
  )
}

export type GestureSample = Omit<
  PeachGestureEvent,
  'type' | 'surface' | 'node' | 'timeMs' | 'recognizer'
>

function gestureEvent(input: GestureSample, previous: GestureEvent | null): GestureEvent {
  return {
    x: input.x,
    y: input.y,
    windowX: input.surfaceX,
    windowY: input.surfaceY,
    translation: { x: input.translationX, y: input.translationY },
    delta: {
      x: input.translationX - (previous?.translation.x ?? 0),
      y: input.translationY - (previous?.translation.y ?? 0),
    },
    velocity: { x: input.velocityX, y: input.velocityY },
    focal: { x: input.focalX, y: input.focalY },
    scale: input.scale,
    rotation: input.rotation,
    pointers: input.pointers,
    inside: input.pointerInside,
    source: input.source ?? 'touch',
    durationMs: input.durationMs,
  }
}

const finished = new Set<GestureState>([
  GestureState.ended,
  GestureState.failed,
  GestureState.cancelled,
])

export type Slot = {
  previous: GestureEvent | null
  state: GestureState
  custom?: {
    queue: PointerBatch[]
    waiting?: (batch: PointerBatch) => void
    running: boolean
  }
}

export function deliver(
  handlers: GestureHandlers,
  slot: Slot,
  input: GestureSample,
  update = true,
) {
  const event = gestureEvent(input, slot.previous)
  const changed = input.state !== input.oldState
  slot.state = input.state
  if (changed && input.state === GestureState.began) {
    slot.previous = null
    event.delta = event.translation
    handlers.onBegin?.(event)
  }
  if (changed && input.state === GestureState.active) handlers.onStart?.(event)
  if (update && !changed && input.state === GestureState.active)
    handlers.onChange?.(event)
  if (changed && finished.has(input.state)) {
    const success = input.state === GestureState.ended
    if (input.oldState === GestureState.active) handlers.onEnd?.(event, success)
    handlers.onFinalize?.(event, success)
  }
  slot.previous = event
}

export function publishGestureOutputs(
  outputs: GestureOutputs,
  sample: GestureSample,
  batch: (update: () => void) => void,
) {
  batch(() => {
    outputs.state?.sampleGesture(sample.state)
    if (sample.state === GestureState.active || sample.oldState === GestureState.active) {
      outputs.velocityX?.sampleGesture(sample.velocityX)
      outputs.velocityY?.sampleGesture(sample.velocityY)
    }
    if (sample.state !== GestureState.active) return
    for (const key of gestureOutputKeys) {
      if (key !== 'state' && key !== 'velocityX' && key !== 'velocityY')
        outputs[key]?.sampleGesture(sample[key])
    }
  })
}

export function deliverSample(
  gesture: Gesture,
  slot: Slot,
  sample: GestureSample,
  batch: (update: () => void) => void,
) {
  if (gesture.outputs) publishGestureOutputs(gesture.outputs, sample, batch)
  const { translationX, translationY } = gesture.changeThresholds ?? {}
  const previous = slot.previous?.translation
  const crossed = (next: number, last: number, range?: Range) =>
    (range?.[0] !== undefined && next <= range[0] !== last <= range[0]) ||
    (range?.[1] !== undefined && next >= range[1] !== last >= range[1])
  deliver(
    gesture.handlers,
    slot,
    sample,
    (!translationX && !translationY) ||
      crossed(sample.translationX, previous?.x ?? 0, translationX) ||
      crossed(sample.translationY, previous?.y ?? 0, translationY),
  )
}

export function dispatchPointers(
  slot: Slot,
  gesture: Gesture,
  batch: PointerBatch,
  control: (pointers: number) => GestureControl,
) {
  if (gesture.custom) runCustom(slot, gesture.custom, batch, control)
  gesture.handlers.onPointers?.(batch, control(batch.pointers.length))
  if (
    slot.state === GestureState.began ||
    (batch.phase === 'down' && slot.state !== GestureState.active)
  ) {
    gesture.handlers.onPointersBeforeStart?.(batch, control(batch.pointers.length))
  }
}

function runCustom(
  slot: Slot,
  run: CustomGesture,
  batch: PointerBatch,
  control: (pointers: number) => GestureControl,
) {
  const state = slot.custom!
  if (state.waiting) {
    const resolve = state.waiting
    state.waiting = undefined
    resolve(batch)
  } else state.queue.push(batch)
  if (state.running || batch.phase !== 'down') return
  state.running = true
  let pointers = batch.pointers.length
  const input: CustomInput = {
    next: () =>
      new Promise<PointerBatch>((resolve) => {
        const queued = state.queue.shift()
        if (queued) {
          pointers = queued.pointers.length
          resolve(queued)
        } else
          state.waiting = (next) => {
            pointers = next.pointers.length
            resolve(next)
          }
      }),
    activate: () => control(pointers).activate(),
    fail: () => control(pointers).fail(),
    end: () => control(pointers).end(),
    scroll: (axis) => control(pointers).scroll(axis),
  }
  void run(input).finally(() => {
    state.running = false
    state.queue.length = 0
    state.waiting = undefined
  })
}

type MountPlan = (
  target: unknown,
  plan: GesturePlan,
  current: () => Gesture[],
) => () => void

export type GestureAttachment = {
  // a plan of the same shape swaps the callbacks and keeps an active drag; a new shape remounts
  update(plan: GesturePlan): void
  dispose(): void
}

export function attachGesturePlan(
  mount: MountPlan,
  target: unknown,
  plan: GesturePlan,
): GestureAttachment {
  let gestures = flatten(plan)
  let key = signature(plan)
  let release = mount(target, plan, () => gestures)
  return {
    update(next) {
      gestures = flatten(next)
      const nextKey = signature(next)
      if (nextKey === key) return
      key = nextKey
      release()
      release = mount(target, next, () => gestures)
    },
    dispose() {
      release()
      release = () => {}
    },
  }
}

export function useGesturePlan(plan: GesturePlan | undefined, mount: MountPlan) {
  const latest = useRef(plan)
  // each attached element, holding no attachment while the plan is unset
  const attached = useRef(new Map<unknown, GestureAttachment | undefined>())
  useLayoutEffect(() => {
    latest.current = plan
    for (const [target, attachment] of attached.current) {
      if (attachment && plan) attachment.update(plan)
      else {
        attachment?.dispose()
        attached.current.set(target, plan && attachGesturePlan(mount, target, plan))
      }
    }
  })
  // a ref composed without its cleanup detaches with a null call instead
  return useCallback(
    (target: unknown) => {
      const detach = (element: unknown) => {
        attached.current.get(element)?.dispose()
        attached.current.delete(element)
      }
      if (target === null) {
        for (const element of [...attached.current.keys()]) detach(element)
        return
      }
      detach(target)
      const plan = latest.current
      attached.current.set(target, plan && attachGesturePlan(mount, target, plan))
      return () => detach(target)
    },
    [mount],
  )
}

export function createSlot(gesture: Gesture): Slot {
  return {
    previous: null,
    state: GestureState.possible,
    custom: gesture.custom ? { queue: [], running: false } : undefined,
  }
}

export const Gestures = Object.freeze({
  scroll: scrollTarget,
  tap: (options: Options<TapOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.tap(config), callbacks)
  },
  longPress: (options: Options<LongPressOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.longPress(config), callbacks)
  },
  pan: (options: Options<PanOptions> & { wheel?: boolean | WheelPanOptions } = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.pan(config), callbacks)
  },
  pinch: (options: Options<TwoTouchOptions> & { wheel?: boolean } = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.pinch(config), callbacks)
  },
  rotation: (options: Options<TwoTouchOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.rotation(config), callbacks)
  },
  fling: (options: Options<FlingOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.fling(config), callbacks)
  },
  hover: (options: Options<CoreOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.hover(config), callbacks)
  },
  native: (options: Options<NativeViewOptions> = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.nativeView(config), callbacks)
  },
  // straight-line code over pointer batches: await input.next(), then activate
  // or fail. it starts on each first finger down while no run is in progress.
  custom: (run: CustomGesture, options: CommonOptions = {}) => {
    const { config, callbacks } = split(options)
    return gesture(declare.manual(config), callbacks, run)
  },
  simultaneous: (...members: [GesturePlan, ...GesturePlan[]]): GestureGroup => ({
    kind: 'simultaneous',
    members,
  }),
  exclusive: (...members: [GesturePlan, ...GesturePlan[]]): GestureGroup => ({
    kind: 'exclusive',
    members,
  }),
  race: (...members: [GesturePlan, ...GesturePlan[]]): GestureGroup => ({
    kind: 'race',
    members,
  }),
})

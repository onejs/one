import {
  gestureEventType,
  type CompositionKind,
  type GestureState,
  type RecognizerKind,
  type Toggle,
} from './codes'

export const PointerPhase = { down: 0, move: 1, up: 2, cancel: 3 } as const
export type PointerPhase = (typeof PointerPhase)[keyof typeof PointerPhase]

export type PeachRecognizer = number

// peach_recognizer_desc: an omitted field is zero, the surface personality's
// default; a config field counts only with its bit in `set`
export type HitSlop = {
  left: number
  top: number
  right: number
  bottom: number
  width: number
  height: number
}
export type TapConfig = {
  set: number
  taps: number
  minPointers: number
  maxDurationMs: number
  maxDelayMs: number
  maxDist: number
  maxDeltaX: number
  maxDeltaY: number
}
export type LongPressConfig = {
  set: number
  pointers: number
  minDurationMs: number
  maxDist: number
}
// an offset range is [start, end]; an infinite side is unbounded
export type PanConfig = {
  set: number
  minPointers: number
  maxPointers: number
  minDist: number
  minVelocity: number
  minVelocityX: number
  minVelocityY: number
  activeOffsetX: readonly [number, number]
  activeOffsetY: readonly [number, number]
  failOffsetX: readonly [number, number]
  failOffsetY: readonly [number, number]
  activateAfterLongPressMs: number
}
export type FlingConfig = {
  set: number
  pointers: number
  direction: number
}
export type RecognizerGroup<Recognizer = PeachRecognizer> = {
  kind: CompositionKind
  members: readonly (readonly Recognizer[])[]
}
export type RecognizerDesc = {
  kind: RecognizerKind
  flags?: number
  hitSlop?: HitSlop
  cancelsTouchesInView?: Toggle
  delaysTouchesBegan?: Toggle
  delaysTouchesEnded?: Toggle
  tap?: Partial<TapConfig>
  longPress?: Partial<LongPressConfig>
  pan?: Partial<PanConfig>
  fling?: Partial<FlingConfig>
  requireToFail?: readonly PeachRecognizer[]
  simultaneousWith?: readonly PeachRecognizer[]
  blocks?: readonly PeachRecognizer[]
  groups?: readonly RecognizerGroup[]
  wheelSmoothingMs?: number
}

export type GestureSource = 'touch' | 'pointer' | 'wheel'

export type PeachGestureEvent = {
  surface: number
  node: number
  entity?: number | null
  timeMs: number
  x: number
  y: number
  surfaceX: number
  surfaceY: number
  type: typeof gestureEventType
  recognizer: PeachRecognizer
  state: GestureState
  oldState: GestureState
  pointers: number
  pointerInside: boolean
  source?: GestureSource
  translationX: number
  translationY: number
  velocityX: number
  velocityY: number
  durationMs: number
  scale: number
  rotation: number
  focalX: number
  focalY: number
}

export type GesturePointer = {
  pointer: number
  // a contact that did not change in this batch
  stationary: boolean
  x: number
  y: number
  surfaceX: number
  surfaceY: number
}

declare global {
  var peachGesturePointer: (
    handle: string,
    phase: PointerPhase,
    points: GesturePointer[],
    contentTouch?: boolean,
  ) => void
}

export type ArenaConfig = {
  kind: RecognizerKind
  enabled: boolean
  outside: boolean
  slop: readonly [number, number, number, number, number, number] | null
  averageTouches: boolean
  manual: boolean
  maxPointers: number
  minDist: number
  minVelocity: number
  minVelocityX: number
  minVelocityY: number
  activeX: readonly [number, number]
  activeY: readonly [number, number]
  failX: readonly [number, number]
  failY: readonly [number, number]
  afterLongPress: number
  taps: number
  maxDuration: number
  maxDelay: number
  maxDist: number
  maxDx: number
  maxDy: number
  minPointers: number
  minDuration: number
  pressDist: number
  pointers: number
  direction: number
  activateOnStart: boolean
  staysWhenOutside: boolean
  uiControl: boolean
  cancelsTouches: boolean
  disallowInterruption: boolean
  yieldsToContinuous: boolean
  requireToFail: number[]
  simultaneousWith: number[]
  blocks: number[]
  groups: readonly RecognizerGroup<number>[]
  wheel?: boolean
  wheelSmoothingMs?: number
  simultaneousWithScroll?: boolean
}

export type ArenaEvent = {
  tag: number
  state: GestureState
  old: GestureState
  pointers: number
  pointerInside: boolean
  x: number
  y: number
  absX: number
  absY: number
  duration: number
  translationX: number
  translationY: number
  velocityX: number
  velocityY: number
  scale: number
  rotation: number
  focalX: number
  focalY: number
  time: number
  wheel?: boolean
}

export type Rect = {
  left: number
  top: number
  width: number
  height: number
  scroll: boolean
}
export type Touch = { id: number; x: number; y: number }

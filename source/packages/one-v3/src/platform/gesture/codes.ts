export const gestureEventType = 5

export const RecognizerKind = {
  tap: 1,
  pan: 2,
  longPress: 3,
  pinch: 4,
  rotation: 5,
  fling: 6,
  manual: 7,
  hover: 8,
  nativeView: 9,
} as const
export type RecognizerKind = (typeof RecognizerKind)[keyof typeof RecognizerKind]

// react-native-gesture-handler's state numbers
export const GestureState = {
  possible: 0,
  failed: 1,
  began: 2,
  cancelled: 3,
  active: 4,
  ended: 5,
} as const
export type GestureState = (typeof GestureState)[keyof typeof GestureState]

export const RecognizerFlag = {
  disabled: 1,
  cancelsWhenOutside: 2,
  hitSlop: 4,
  avgTouches: 8,
  manualActivation: 16,
  activateOnStart: 32,
  staysWhenOutside: 64,
  uiControl: 128,
  disallowInterruption: 256,
  yieldsToContinuous: 512,
  failsPastTouchSlop: 1024,
  wheel: 2048,
  simultaneousWithScroll: 4096,
} as const

// a setting that default leaves to the surface personality
export const Toggle = { default: 0, on: 1, off: 2 } as const
export type Toggle = (typeof Toggle)[keyof typeof Toggle]

export const TapField = {
  taps: 1,
  maxDurationMs: 2,
  maxDelayMs: 4,
  maxDist: 8,
  maxDeltaX: 16,
  maxDeltaY: 32,
  minPointers: 64,
} as const
export const LongPressField = { minDurationMs: 1, maxDist: 2, pointers: 4 } as const
export const FlingField = { pointers: 1, direction: 2 } as const
// react-native-gesture-handler's Directions bits; a diagonal sets two
export const FlingDirection = { right: 1, left: 2, up: 4, down: 8 } as const
export const PanField = {
  minPointers: 1,
  maxPointers: 2,
  minDist: 4,
  minVelocity: 8,
  minVelocityX: 16,
  minVelocityY: 32,
  activeOffsetX: 64,
  activeOffsetY: 128,
  failOffsetX: 256,
  failOffsetY: 512,
  activateAfterLongPressMs: 1024,
} as const

export const CompositionKind = { race: 1, exclusive: 2, simultaneous: 3 } as const
export type CompositionKind = (typeof CompositionKind)[keyof typeof CompositionKind]

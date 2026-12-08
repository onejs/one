import type { Kernel } from '../kernel/kernel'

export type LinearLoopAnimationGraph = {
  kind: 'linearLoop'
  anchorEpochMs: number
  anchorValue: number
  from: number
  to: number
  periodMs: number
}

export type SpringAnimationGraph = {
  kind: 'spring'
  anchorEpochMs: number
  // fractional start time lost when a relative delay joins an epoch timestamp.
  anchorOffsetMs?: number
  from: number
  to: number
  stiffness: number
  damping: number
  mass: number
  initialVelocity: number
  // time after anchor at which the spring is treated as settled; sampling at
  // or past it returns `to` exactly. this is either the requested fixed
  // duration or the react native rest time, precomputed so all consumers agree.
  restMs: number
}

export type TimedAnimationGraph = {
  kind: 'timed'
  anchorEpochMs: number
  from: number
  to: number
  durationMs: number
  // css-style cubic-bezier easing control points; (x1,y1) and (x2,y2) with
  // implicit endpoints (0,0) and (1,1). identity-x points (1/3, 2/3) mean
  // eased progress is a direct polynomial of linear progress and the sampler
  // skips the x solve entirely.
  x1: number
  y1: number
  x2: number
  y2: number
}

export type FormSheetSettleAnimationGraph = {
  kind: 'formSheetSettle'
  anchorEpochMs: number
  from: number
  to: number
  stiffness: number
  damping: number
  initialVelocity: number
  restDistance: number
  restSpeed: number
}

export type InterpolateAnimationGraph = {
  kind: 'interpolate'
  parent: CurveAnimationGraph
  inputRange: number[]
  outputRange: number[]
  clamp: boolean
}

export type NativeAnimationGraph =
  | LinearLoopAnimationGraph
  | SpringAnimationGraph
  | TimedAnimationGraph
  | FormSheetSettleAnimationGraph
  | InterpolateAnimationGraph
  | ProgramAnimationGraph

// one side of react-native's interpolate extrapolation
export type AnimatedExtrapolation = 'extend' | 'clamp' | 'identity'

// a value's program over its input, postfix over a stack, exactly as the
// native step runs it. interpolateColor is the root op only; its stops are r,
// g, b, a (0-255) per input stop, and it extends on both sides like RN's
// color interpolation.
export type AnimatedProgramOp =
  | { op: 'input' }
  | { op: 'const'; value: number }
  | { op: 'add' | 'sub' | 'mul' | 'div' | 'min' | 'max' | 'gt' }
  | { op: 'mod'; modulus: number }
  | {
      op: 'interpolate'
      inputRange: number[]
      outputRange: number[]
      left: AnimatedExtrapolation
      right: AnimatedExtrapolation
    }
  | { op: 'interpolateColor'; inputRange: number[]; stops: number[] }

export type CurveAnimationGraph =
  | LinearLoopAnimationGraph
  | SpringAnimationGraph
  | TimedAnimationGraph
  | FormSheetSettleAnimationGraph

export type AnimationExpressionOp =
  | Exclude<AnimatedProgramOp, { op: 'input' | 'mod' | 'interpolateColor' }>
  | { op: 'curve'; graph: CurveAnimationGraph }
  | { op: 'springChain'; data: Float64Array; offset: number; count: number }
  | { op: 'sin' | 'cos' | 'pow' | 'quotient' | 'select' }

export type ProgramAnimationGraph = {
  kind: 'program'
  program: AnimationExpressionOp[]
}

export type ScrollAnimationGraph = {
  kind: 'scroll'
  // the scroll view on the presented node's own surface
  sourceViewTag: number
  axis: 'x' | 'y'
  // the value over the presented offset, which it reads in input slot 1; an empty kernel is
  // the offset itself
  kernel: Kernel
}

// a react-native Animated drive's value, which the compositor steps natively:
// `drive` is the shell's id for the drive, `value` its index in the drive's
// values
export type DriveAnimationGraph = {
  kind: 'drive'
  drive: number
  value: number
  program: AnimatedProgramOp[]
}

// an AnimatedColor's packed color: each of r, g, b and a is a drive's value or
// the number the channel holds
export type DriveColorChannel = { drive: number; value: number } | { constant: number }

export type DriveColorAnimationGraph = {
  kind: 'driveColor'
  channels: [DriveColorChannel, DriveColorChannel, DriveColorChannel, DriveColorChannel]
}

export interface NativeAnimationGraphSpring {
  stiffness?: number
  damping?: number
  mass?: number
  velocity?: number
  bounciness?: number
  speed?: number
  overshootClamping?: boolean
  restSpeedThreshold?: number
  restDisplacementThreshold?: number
}

export type NativeAnimationGraphNode =
  | {
      t: 'timing'
      valueId: number
      from: number
      // from seeds the value once; implicit legs acquire it on activation.
      fromCurrent?: boolean
      to: number
      duration: number
      // react-native's 60 fps easing sample table; a timing without one is
      // linear
      frames?: number[]
    }
  | {
      t: 'spring'
      valueId: number
      from: number
      to: number
      spring?: NativeAnimationGraphSpring
    }
  | {
      t: 'decay'
      valueId: number
      from: number
      velocity: number
      deceleration: number
    }
  | { t: 'delay'; ms: number }
  | {
      t: 'loop'
      child: NativeAnimationGraphNode
      iterations: number
      resetBeforeIteration: boolean
    }
  | { t: 'sequence'; children: NativeAnimationGraphNode[] }
  | {
      t: 'parallel'
      children: NativeAnimationGraphNode[]
      stopTogether: boolean
    }

export function isExactSeekableAnimationGraph(root: unknown): boolean {
  if (!root || typeof root !== 'object' || !('t' in root)) return false
  return (
    root.t === 'decay' ||
    (root.t === 'timing' && !('fromCurrent' in root && root.fromCurrent === true))
  )
}

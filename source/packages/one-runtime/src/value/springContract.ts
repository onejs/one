export interface SpringInput {
  // the animation target. optional here because `resolveSpringConfig`
  // resolves only the *physics* (stiffness/damping/mass/thresholds), which
  // is target-independent — `toValue` is consumed separately as
  // `createRNSpringSampler`'s explicit 3rd arg. internal callers that
  // already carry the target as `to` (anim-driver `AnimSpec`) pass it that
  // way; RN public-config callers pass `toValue`. neither is read here.
  toValue?: number
  velocity?: number
  bounciness?: number
  speed?: number
  tension?: number
  friction?: number
  stiffness?: number
  damping?: number
  mass?: number
  overshootClamping?: boolean
  restDisplacementThreshold?: number
  restSpeedThreshold?: number
  // accepted as an alias by some legacy callers (Swipeable). RN itself only
  // has restSpeedThreshold; map it through.
  restVelocityThreshold?: number
  // engine-owned uikit springs end on uikit's combined epsilon instead of
  // RN's rest thresholds (native/animation/spring.h uikitEnded)
  uikitRestEpsilon?: number
  uikit?: readonly [
    response: number,
    dampingRatio: number,
    restPixels?: number,
    restSpan?: number,
  ]
  animationKitScalarEpsilon?: number
}

export interface ResolvedSpring {
  stiffness: number
  damping: number
  mass: number
  initialVelocity: number
  overshootClamping: boolean
  restDisplacementThreshold: number
  restSpeedThreshold: number
  uikitRestEpsilon?: number
  animationKitScalarEpsilon?: number
}

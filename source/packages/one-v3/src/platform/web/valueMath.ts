import {
  CSS_KEYFRAME_STRIDE,
  sampleCSSKeyframes,
  sampleCubicBezierEasing,
} from './cssKeyframes'
import type {
  DecayConfig,
  InterpolationOptions,
  Keyframe,
  SpringConfig,
  TimelineDirection,
  TimelineOptions,
  TimelineSource,
} from '../valueContract'

export type ResolvedBrowserSpring = {
  from: number
  to: number
  stiffness: number
  damping: number
  mass: number
  velocity: number
  durationMs: number
}

export type ResolvedBrowserDecay =
  | {
      readonly mode: 'rest'
      readonly to: number
      readonly durationMs: 0
    }
  | {
      readonly mode: 'spring'
      readonly spring: ResolvedBrowserSpring
      readonly to: number
      readonly durationMs: number
    }
  | {
      readonly mode: 'free'
      readonly from: number
      readonly distanceScale: number
      readonly rate: number
      readonly to: number
      readonly durationMs: number
      readonly clamp?: readonly [number, number]
    }
  | {
      readonly mode: 'rubber-band'
      readonly from: number
      readonly distanceScale: number
      readonly rate: number
      readonly hitMs: number
      readonly bounce: ResolvedBrowserSpring
      readonly to: number
      readonly durationMs: number
    }

export function sampleTiming(
  from: number,
  to: number,
  elapsedMs: number,
  durationMs: number,
  easing: readonly [number, number, number, number],
): number {
  if (elapsedMs <= 0) return from
  if (elapsedMs >= durationMs) return to
  return (
    from +
    (to - from) *
      sampleCubicBezierEasing(
        elapsedMs / durationMs,
        easing[0],
        easing[1],
        easing[2],
        easing[3],
      )
  )
}

// the css keyframes leaf's direction bits: 1 reverses, 2 alternates
const TIMELINE_DIRECTIONS: Record<TimelineDirection, number> = {
  normal: 0,
  reverse: 1,
  alternate: 2,
  'alternate-reverse': 3,
}

export function timeline(
  frames: readonly Keyframe[],
  { iterations = 1, direction = 'normal' }: TimelineOptions = {},
): TimelineSource {
  const first = frames[0]
  const last = frames.at(-1)
  if (
    !first ||
    !last ||
    frames.length < 2 ||
    first.at !== 0 ||
    !Number.isFinite(last.at) ||
    last.at <= 0
  ) {
    throw new Error('a timeline needs at least two keyframes starting at zero')
  }
  if (!(iterations > 0) || !(direction in TIMELINE_DIRECTIONS))
    throw new Error('a timeline needs positive iterations and a keyframe direction')
  let previous = -1
  const stops = frames.flatMap(({ at, value, easing = [0, 0, 1, 1] }) => {
    const offset = at / last.at
    if (
      !Number.isFinite(offset) ||
      offset <= previous ||
      !Number.isFinite(value) ||
      easing.length !== 4 ||
      !easing.every(Number.isFinite) ||
      easing[0] < 0 ||
      easing[0] > 1 ||
      easing[2] < 0 ||
      easing[2] > 1
    ) {
      throw new Error('invalid timeline keyframe')
    }
    previous = offset
    return [offset, value, ...easing]
  })
  const source = {
    kind: 'timeline' as const,
    duration: last.at,
    iterations,
    direction,
    to: 0,
    stops,
  }
  source.to = sampleTimeline(
    source,
    Number.isFinite(iterations) ? last.at * iterations : 0,
  )
  return Object.freeze({ ...source, stops: Object.freeze(stops) })
}

// the css keyframes leaf's pool for one run from clock, filled at both ends;
// -1 iterations repeat without end
export function timelinePool(source: TimelineSource, clock: number): number[] {
  return [
    clock,
    source.duration,
    Number.isFinite(source.iterations) ? source.iterations : -1,
    TIMELINE_DIRECTIONS[source.direction],
    3,
    0,
    0,
    source.stops.length / CSS_KEYFRAME_STRIDE,
    0,
    ...source.stops,
  ]
}

// the value elapsedMs into the run, as the native css keyframes leaf samples it
export function sampleTimeline(source: TimelineSource, elapsedMs: number): number {
  return sampleCSSKeyframes(timelinePool(source, 0), 0, elapsedMs)
}

function evaluateSpringAt(
  fromValue: number,
  spring: Pick<ResolvedBrowserSpring, 'stiffness' | 'damping' | 'mass' | 'velocity'>,
  toValue: number,
  tSeconds: number,
): { position: number; velocity: number } {
  const c = spring.damping
  const m = spring.mass
  const k = spring.stiffness
  const v0 = -spring.velocity

  const zeta = c / (2 * Math.sqrt(k * m))
  const omega0 = Math.sqrt(k / m)
  const x0 = toValue - fromValue

  if (zeta < 1) {
    const omega1 = omega0 * Math.sqrt(1 - zeta * zeta)
    const envelope = Math.exp(-zeta * omega0 * tSeconds)
    const sine = Math.sin(omega1 * tSeconds)
    const cosine = Math.cos(omega1 * tSeconds)
    const position =
      toValue - envelope * (((v0 + zeta * omega0 * x0) / omega1) * sine + x0 * cosine)
    const velocity =
      zeta *
        omega0 *
        envelope *
        ((sine * (v0 + zeta * omega0 * x0)) / omega1 + x0 * cosine) -
      envelope * (cosine * (v0 + zeta * omega0 * x0) - omega1 * x0 * sine)
    return { position, velocity }
  }
  if (zeta > 1 + 1e-7) {
    const fast = -omega0 * (zeta + Math.sqrt(zeta * zeta - 1))
    const slow = (omega0 * omega0) / fast
    const a = (v0 - fast * x0) / (slow - fast)
    const b = x0 - a
    const first = a * Math.exp(slow * tSeconds)
    const second = b * Math.exp(fast * tSeconds)
    return { position: toValue - first - second, velocity: -slow * first - fast * second }
  }
  const envelope = Math.exp(-omega0 * tSeconds)
  const position = toValue - envelope * (x0 + (v0 + omega0 * x0) * tSeconds)
  const velocity =
    envelope * (v0 * (tSeconds * omega0 - 1) + tSeconds * x0 * (omega0 * omega0))
  return { position, velocity }
}

function springRestMs(
  from: number,
  to: number,
  spring: Pick<ResolvedBrowserSpring, 'stiffness' | 'damping' | 'mass' | 'velocity'>,
): number | null {
  const sample = (ms: number) => evaluateSpringAt(from, spring, to, ms / 1000)
  // rest is the point the spring can no longer move a thousandth of its travel, in any unit.
  const omega = Math.sqrt(spring.stiffness / spring.mass)
  const rest = 0.001 * Math.max(Math.abs(to - from), Math.abs(spring.velocity) / omega)
  const atRest = ({ position, velocity }: ReturnType<typeof sample>) =>
    Math.abs(to - position) <= rest && Math.abs(velocity) <= rest * omega
  for (let t = 16; t <= 30000; t += 16) {
    const step = sample(t)
    if (!Number.isFinite(step.position) || !Number.isFinite(step.velocity)) return null
    if (!atRest(step)) continue
    let lower = t - 16
    let upper = t
    for (let i = 0; i < 20; i++) {
      const middle = (lower + upper) / 2
      if (atRest(sample(middle))) upper = middle
      else lower = middle
    }
    return upper
  }
  return null
}

export function resolveSpring(
  from: number,
  to: number,
  config: SpringConfig,
): ResolvedBrowserSpring {
  const { stiffness, damping, mass, velocity = 0, restMs } = config
  if (
    ![stiffness, damping, mass, velocity].every(Number.isFinite) ||
    stiffness <= 0 ||
    damping < 0 ||
    mass <= 0 ||
    (restMs !== undefined && restMs < 0)
  ) {
    throw new Error('invalid spring parameters')
  }
  if (
    damping === 0 ||
    !Number.isFinite(from) ||
    !Number.isFinite(to) ||
    (restMs !== undefined && !Number.isFinite(restMs))
  ) {
    throw new Error('spring must settle within thirty seconds')
  }
  const durationMs =
    from === to && velocity === 0
      ? 0
      : (restMs ?? springRestMs(from, to, { stiffness, damping, mass, velocity }))
  if (durationMs === null) throw new Error('spring must settle within thirty seconds')
  return { from, to, stiffness, damping, mass, velocity, durationMs }
}

export function sampleSpring(elapsedMs: number, spring: ResolvedBrowserSpring): number {
  if (elapsedMs <= 0) return spring.from
  if (elapsedMs >= spring.durationMs) return spring.to
  return evaluateSpringAt(spring.from, spring, spring.to, elapsedMs / 1000).position
}

const DEFAULT_DECELERATION = 0.998
const IOS_RUBBER_BAND_FACTOR = 0.55
const DECAY_STOP_VELOCITY = 0.5
const MAX_DECAY_MS = 30_000
const BOUNCE_STIFFNESS = 180
const BOUNCE_DAMPING = 2 * Math.sqrt(BOUNCE_STIFFNESS)

export function resolveDecay(
  from: number,
  velocity: number,
  config: DecayConfig = {},
): ResolvedBrowserDecay {
  const deceleration = config.deceleration ?? DEFAULT_DECELERATION
  const clamp = config.clamp
  const rubberFactor =
    config.rubberBand === true
      ? IOS_RUBBER_BAND_FACTOR
      : typeof config.rubberBand === 'number'
        ? config.rubberBand
        : 0
  if (
    !Number.isFinite(from) ||
    !Number.isFinite(velocity) ||
    !Number.isFinite(deceleration) ||
    deceleration <= 0 ||
    deceleration >= 1 ||
    !Number.isFinite(rubberFactor) ||
    rubberFactor < 0 ||
    (clamp &&
      (!Number.isFinite(clamp[0]) || !Number.isFinite(clamp[1]) || clamp[0] > clamp[1]))
  ) {
    throw new Error('invalid decay parameters')
  }

  if (clamp && (from < clamp[0] || from > clamp[1])) {
    const bound = from < clamp[0] ? clamp[0] : clamp[1]
    if (rubberFactor > 0) {
      const headingOut =
        (from < clamp[0] && velocity < 0) || (from > clamp[1] && velocity > 0)
      const spring = resolveSpring(from, bound, {
        stiffness: BOUNCE_STIFFNESS,
        damping: BOUNCE_DAMPING,
        mass: 1,
        velocity: headingOut ? velocity * rubberFactor : velocity,
      })
      return { mode: 'spring', spring, to: bound, durationMs: spring.durationMs }
    }
    return { mode: 'rest', to: bound, durationMs: 0 }
  }

  if (Math.abs(velocity) <= DECAY_STOP_VELOCITY) {
    return { mode: 'rest', to: from, durationMs: 0 }
  }

  const rate = -Math.log(deceleration)
  const distanceScale = velocity / (1000 * rate)
  const tFree = Math.min(
    MAX_DECAY_MS,
    Math.log(Math.abs(velocity) / DECAY_STOP_VELOCITY) / rate,
  )
  const freeTo = from + distanceScale * (1 - Math.exp(-rate * tFree))

  if (!clamp || (freeTo >= clamp[0] && freeTo <= clamp[1])) {
    return {
      mode: 'free',
      from,
      distanceScale,
      rate,
      to: freeTo,
      durationMs: tFree,
      clamp,
    }
  }

  const bound = velocity > 0 ? clamp[1] : clamp[0]
  const ratio = (bound - from) / distanceScale
  const hitMs =
    ratio <= 0 ? 0 : ratio >= 1 ? tFree : Math.min(tFree, -Math.log(1 - ratio) / rate)

  if (rubberFactor <= 0) {
    return {
      mode: 'free',
      from,
      distanceScale,
      rate,
      to: bound,
      durationMs: hitMs,
      clamp,
    }
  }

  const hitVelocity = velocity * Math.exp(-rate * hitMs)
  const bounce = resolveSpring(bound, bound, {
    stiffness: BOUNCE_STIFFNESS,
    damping: BOUNCE_DAMPING,
    mass: 1,
    velocity: hitVelocity * rubberFactor,
  })
  return {
    mode: 'rubber-band',
    from,
    distanceScale,
    rate,
    hitMs,
    bounce,
    to: bound,
    durationMs: hitMs + bounce.durationMs,
  }
}

export function sampleDecay(elapsedMs: number, decay: ResolvedBrowserDecay): number {
  if (decay.mode === 'rest') return decay.to
  if (decay.mode === 'spring') return sampleSpring(elapsedMs, decay.spring)
  if (elapsedMs <= 0) return decay.from
  if (elapsedMs >= decay.durationMs) return decay.to
  if (decay.mode === 'free') {
    const raw = decay.from + decay.distanceScale * (1 - Math.exp(-decay.rate * elapsedMs))
    return decay.clamp ? Math.min(Math.max(raw, decay.clamp[0]), decay.clamp[1]) : raw
  }
  if (elapsedMs < decay.hitMs) {
    return decay.from + decay.distanceScale * (1 - Math.exp(-decay.rate * elapsedMs))
  }
  return sampleSpring(elapsedMs - decay.hitMs, decay.bounce)
}

export function validateInterpolation(
  inputRange: readonly number[],
  outputRange: readonly number[],
): void {
  if (
    inputRange.length < 2 ||
    inputRange.length !== outputRange.length ||
    inputRange.some((n, i) => !Number.isFinite(n) || (i > 0 && n <= inputRange[i - 1]!))
  ) {
    throw new Error(
      'interpolation ranges must have matching lengths and increasing inputs',
    )
  }
  if (outputRange.some((n) => !Number.isFinite(n))) {
    throw new Error('interpolation outputs must be finite')
  }
}

export function sampleInterpolation(
  x: number,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options: InterpolationOptions,
): number {
  let index = 1
  for (; index < inputRange.length - 1; index++) {
    if (inputRange[index]! >= x) break
  }
  const segment = index - 1
  const next = segment + 1
  const inMin = inputRange[segment]!
  const inMax = inputRange[next]!
  const outMin = outputRange[segment]!
  const outMax = outputRange[next]!
  let result = x
  if (result < inMin) {
    if (options.left === 'identity') return result
    if (options.left === 'clamp') result = inMin
  }
  if (result > inMax) {
    if (options.right === 'identity') return result
    if (options.right === 'clamp') result = inMax
  }
  if (outMin === outMax) return outMin
  if (inMin === inMax) return x <= inMin ? outMin : outMax
  if (inMin === -Infinity) result = -result
  else if (inMax === Infinity) result = result - inMin
  else result = (result - inMin) / (inMax - inMin)
  const output =
    outMin === -Infinity
      ? -result
      : outMax === Infinity
        ? result + outMin
        : result * (outMax - outMin) + outMin
  if (!Number.isFinite(output)) throw new Error('nonfinite interpolation output')
  return output
}

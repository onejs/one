import {
  sampleCSSKeyframes,
  sampleCubicBezierEasing,
} from '../../../one-v3/src/platform/web/cssKeyframes'
import { sampleWebFormSheetSpring } from '../value/form-sheet-spring'
import {
  KERNEL_EXTRAPOLATION,
  KERNEL_LEAF_KIND,
  KERNEL_OP,
  type Kernel,
} from '../value/kernelContract'
import { transitionNumberMath } from '../value/transition-scalar'
import type { CurveAnimationGraph } from '../value/animationGraphContract'
import type { ResolvedSpring } from '../value/springContract'

// the graph a leaf's pool parameters describe (animation-graph.ts curveLeafParams)
function evaluateRNSpringAt(
  fromValue: number,
  resolved: Pick<ResolvedSpring, 'stiffness' | 'damping' | 'mass' | 'initialVelocity'>,
  toValue: number,
  tSeconds: number,
): { position: number; velocity: number } {
  const c = resolved.damping
  const m = resolved.mass
  const k = resolved.stiffness
  const v0 = -resolved.initialVelocity

  const zeta = c / (2 * Math.sqrt(k * m)) // damping ratio
  const omega0 = Math.sqrt(k / m) // undamped angular frequency
  const x0 = toValue - fromValue // oscillation amplitude

  const t = tSeconds
  let position: number
  let velocity: number
  if (zeta < 1) {
    // under-damped
    const omega1 = omega0 * Math.sqrt(1.0 - zeta * zeta) // exponential decay
    const envelope = Math.exp(-zeta * omega0 * t)
    const sine = Math.sin(omega1 * t)
    const cosine = Math.cos(omega1 * t)
    position =
      toValue - envelope * (((v0 + zeta * omega0 * x0) / omega1) * sine + x0 * cosine)
    velocity =
      zeta *
        omega0 *
        envelope *
        ((sine * (v0 + zeta * omega0 * x0)) / omega1 + x0 * cosine) -
      envelope * (cosine * (v0 + zeta * omega0 * x0) - omega1 * x0 * sine)
  } else {
    // critically damped
    const envelope = Math.exp(-omega0 * t)
    position = toValue - envelope * (x0 + (v0 + omega0 * x0) * t)
    velocity = envelope * (v0 * (t * omega0 - 1) + t * x0 * (omega0 * omega0))
  }
  return { position, velocity }
}

// match the core's spring graph rest search in native/animation/spring.cpp.
export function springRestMs(
  from: number,
  to: number,
  spring: Pick<
    ResolvedSpring,
    | 'stiffness'
    | 'damping'
    | 'mass'
    | 'initialVelocity'
    | 'restDisplacementThreshold'
    | 'restSpeedThreshold'
  >,
): number | null {
  const sample = (ms: number) => evaluateRNSpringAt(from, spring, to, ms / 1000)
  const atRest = ({ position, velocity }: ReturnType<typeof sample>) =>
    Math.abs(to - position) <= spring.restDisplacementThreshold &&
    Math.abs(velocity) <= spring.restSpeedThreshold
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

function sampleWebCurve(
  graph: Exclude<CurveAnimationGraph, { kind: 'formSheetSettle' }>,
  epochMs: number,
): number {
  if (graph.kind === 'spring') {
    const elapsed = epochMs - graph.anchorEpochMs - (graph.anchorOffsetMs ?? 0)
    if (elapsed <= 0) return graph.from
    if (elapsed >= graph.restMs) return graph.to
    return evaluateRNSpringAt(graph.from, graph, graph.to, elapsed / 1000).position
  }
  if (graph.kind === 'timed') {
    const elapsed = epochMs - graph.anchorEpochMs
    if (elapsed <= 0) return graph.from
    if (elapsed >= graph.durationMs) return graph.to
    return (
      graph.from +
      (graph.to - graph.from) *
        sampleCubicBezierEasing(
          elapsed / graph.durationMs,
          graph.x1,
          graph.y1,
          graph.x2,
          graph.y2,
        )
    )
  }
  const span = graph.to - graph.from
  if (span === 0) return graph.anchorValue
  const progressed = ((epochMs - graph.anchorEpochMs) / graph.periodMs) * span
  const wrapped = (graph.anchorValue + progressed - graph.from) % span
  return graph.from + (wrapped < 0 ? wrapped + span : wrapped)
}

function leafGraph(
  kind: number,
  p: readonly number[],
  at: number,
): Exclude<CurveAnimationGraph, { kind: 'formSheetSettle' }> {
  const anchorEpochMs = p[at]!
  if (kind === KERNEL_LEAF_KIND.spring)
    return {
      kind: 'spring',
      anchorEpochMs,
      from: p[at + 1]!,
      to: p[at + 2]!,
      stiffness: p[at + 3]!,
      damping: p[at + 4]!,
      mass: p[at + 5]!,
      initialVelocity: p[at + 6]!,
      restMs: p[at + 7]!,
      anchorOffsetMs: p[at + 8]!,
    }
  if (kind === KERNEL_LEAF_KIND.timed)
    return {
      kind: 'timed',
      anchorEpochMs,
      from: p[at + 1]!,
      to: p[at + 2]!,
      durationMs: p[at + 3]!,
      x1: p[at + 4]!,
      y1: p[at + 5]!,
      x2: p[at + 6]!,
      y2: p[at + 7]!,
    }
  return {
    kind: 'linearLoop',
    anchorEpochMs,
    anchorValue: p[at + 1]!,
    from: p[at + 2]!,
    to: p[at + 3]!,
    periodMs: p[at + 4]!,
  }
}

// motion.cpp sampleLeaf's form sheet settle: at rest from its first rest time, parameter 8, on
function formSheetLeaf(p: readonly number[], at: number, epochMs: number): number {
  const elapsed = epochMs - p[at]!
  if (elapsed >= p[at + 8]!) return p[at + 2]!
  const from = p[at + 1]!
  const to = p[at + 2]!
  return (
    to + sampleWebFormSheetSpring(from - to, p[at + 5]!, elapsed, p[at + 3]!, p[at + 4]!)
  )
}

// the typescript runner: appends the value of every instruction from values.length on, so a
// kernel that only grew since the last run at the same inputs samples each new instruction once
export function runKernel(
  kernel: Kernel,
  inputs: ArrayLike<number>,
  values: number[],
): void {
  const { code, pool } = kernel
  for (let index = values.length; index < code.length; index++) {
    const [op, a, b, c, imm] = code[index]!
    switch (op) {
      case KERNEL_OP.constant:
        values.push(imm)
        break
      case KERNEL_OP.input:
        values.push(inputs[a]! - imm)
        break
      case KERNEL_OP.add:
        values.push(values[a]! + values[b]!)
        break
      case KERNEL_OP.sub:
        values.push(values[a]! - values[b]!)
        break
      case KERNEL_OP.mul:
        values.push(values[a]! * values[b]!)
        break
      case KERNEL_OP.div:
        values.push(values[b]! === 0 ? 0 : values[a]! / values[b]!)
        break
      case KERNEL_OP.min:
        values.push(Math.min(values[a]!, values[b]!))
        break
      case KERNEL_OP.max:
        values.push(Math.max(values[a]!, values[b]!))
        break
      case KERNEL_OP.gt:
        values.push(values[a]! > values[b]! ? 1 : 0)
        break
      case KERNEL_OP.gte:
        values.push(values[a]! >= values[b]! ? 1 : 0)
        break
      case KERNEL_OP.select:
        values.push(values[a] !== 0 ? values[b]! : values[c]!)
        break
      case KERNEL_OP.pow:
        values.push(Math.pow(values[a]!, values[b]!))
        break
      case KERNEL_OP.cbrt:
        values.push(Math.cbrt(values[a]!))
        break
      case KERNEL_OP.exp:
        values.push(Math.exp(values[a]!))
        break
      case KERNEL_OP.sin:
        values.push(Math.sin(values[a]!))
        break
      case KERNEL_OP.cos:
        values.push(Math.cos(values[a]!))
        break
      case KERNEL_OP.neg:
        values.push(-values[a]!)
        break
      case KERNEL_OP.sqrt:
        values.push(Math.sqrt(values[a]!))
        break
      case KERNEL_OP.abs:
        values.push(Math.abs(values[a]!))
        break
      case KERNEL_OP.quotient:
        values.push(values[a]! / values[b]!)
        break
      case KERNEL_OP.sampledCurve:
        values.push(
          transitionNumberMath.sampledCurve(pool.slice(b, b + c), values[a]!, imm),
        )
        break
      case KERNEL_OP.presentationSpring:
        values.push(
          transitionNumberMath.presentationSpring(values[a]!, values[b]!, values[c]!),
        )
        break
      case KERNEL_OP.leaf:
        if (a === KERNEL_LEAF_KIND.cssKeyframes) {
          values.push(sampleCSSKeyframes(pool, b, inputs[c]!))
        } else if (a === KERNEL_LEAF_KIND.stepped) {
          const elapsed = inputs[c]! - pool[b]!
          const from = pool[b + 1]!
          const to = pool[b + 2]!
          const duration = pool[b + 3]!
          const jumps = pool[b + 6]!
          const step = Math.floor((elapsed / duration) * pool[b + 4]!) + pool[b + 5]!
          values.push(
            elapsed < 0
              ? from
              : elapsed >= duration
                ? to
                : from + (to - from) * (Math.min(jumps, step) / jumps),
          )
        } else {
          values.push(
            a === KERNEL_LEAF_KIND.formSheetSettle
              ? formSheetLeaf(pool, b, inputs[c]!)
              : sampleWebCurve(leafGraph(a, pool, b), inputs[c]!),
          )
        }
        break
      case KERNEL_OP.mod:
        values.push(((values[a]! % imm) + imm) % imm)
        break
      case KERNEL_OP.interpolate:
        values.push(interpolate(values[a]!, pool, b, c, Math.floor(imm / 4), imm % 4))
        break
      case KERNEL_OP.reanimatedInterpolate:
        values.push(
          reanimatedInterpolate(
            values[a]!,
            pool.slice(b, b + c),
            pool.slice(b + c, b + 2 * c),
            Math.floor(imm / 4),
            imm % 4,
          ),
        )
        break
      case KERNEL_OP.iosPixelRound: {
        const value = values[a]!
        const whole = Math.floor(value)
        values.push(
          imm === 1
            ? Math.sign(value) * Math.round(Math.abs(value))
            : whole + Math.round((value - whole) * imm) / imm,
        )
        break
      }
      case KERNEL_OP.androidEventRound: {
        const pixels = Math.round(values[a]! * imm) / imm
        values.push(Math.fround(Math.fround(Math.round(pixels * imm)) / Math.fround(imm)))
        break
      }
      case KERNEL_OP.interpolateColor:
        values.push(interpolateColor(values[a]!, pool, b, c))
        break
      default:
        throw new Error(`unknown kernel op ${op}`)
    }
  }
}

// AnimatedInterpolation findRange over the `length` stops at pool[at]: the segment whose end is
// the first stop at or past x (motion.cpp findRange)
function findRange(x: number, pool: readonly number[], at: number, length: number) {
  let index = 1
  for (; index < length - 1; index++) if (pool[at + index]! >= x) break
  return index - 1
}

// react-native AnimatedInterpolation over the stops at pool[at], then their outputs, with each
// side's KERNEL_EXTRAPOLATION; motion.cpp interpolate is the native twin
function interpolate(
  x: number,
  pool: readonly number[],
  at: number,
  length: number,
  left: number,
  right: number,
): number {
  const index = findRange(x, pool, at, length)
  const next = length > 1 ? index + 1 : index
  const inMin = pool[at + index]!
  const inMax = pool[at + next]!
  const outMin = pool[at + length + index]!
  const outMax = pool[at + length + next]!
  let result = x
  if (result < inMin) {
    if (left === KERNEL_EXTRAPOLATION.identity) return result
    if (left === KERNEL_EXTRAPOLATION.clamp) result = inMin
  }
  if (result > inMax) {
    if (right === KERNEL_EXTRAPOLATION.identity) return result
    if (right === KERNEL_EXTRAPOLATION.clamp) result = inMax
  }
  if (outMin === outMax) return outMin
  if (inMin === inMax) return x <= inMin ? outMin : outMax
  if (inMin === -Infinity) result = -result
  else if (inMax === Infinity) result = result - inMin
  else result = (result - inMin) / (inMax - inMin)
  if (outMin === -Infinity) return -result
  if (outMax === Infinity) return result + outMin
  return result * (outMax - outMin) + outMin
}

// react-native iOS color interpolation over the stops at pool[at], then r, g, b, a (0-255) per
// stop: each channel rounds like Math.round and keeps its low byte, packed 0xAARRGGBB unsigned
// (motion.cpp interpolateColor)
function interpolateColor(
  x: number,
  pool: readonly number[],
  at: number,
  length: number,
) {
  const index = findRange(x, pool, at, length)
  const next = length > 1 ? index + 1 : index
  const inMin = pool[at + index]!
  const inMax = pool[at + next]!
  const progress = inMin === inMax ? (x <= inMin ? 0 : 1) : (x - inMin) / (inMax - inMin)
  const from = at + length + 4 * index
  const to = at + length + 4 * next
  const channel = (offset: number) => {
    const value =
      pool[from + offset]! + (pool[to + offset]! - pool[from + offset]!) * progress
    return Number.isFinite(value) ? Math.round(value) & 0xff : 0
  }
  return ((channel(3) << 24) | (channel(0) << 16) | (channel(1) << 8) | channel(2)) >>> 0
}

// react-native-reanimated src/interpolation.ts interpolate over extrapolation sides numbered as
// KERNEL_EXTRAPOLATION; motion.cpp reanimatedInterpolate is the native twin
function reanimatedInterpolate(
  x: number,
  input: readonly number[],
  output: readonly number[],
  left: number,
  right: number,
): number {
  const length = input.length
  let segment = length - 1
  if (!(x > input[length - 1]!)) {
    let low = 1
    while (low < segment) {
      const mid = Math.floor((low + segment) / 2)
      if (x <= input[mid]!) segment = mid
      else low = mid + 1
    }
    segment = low
  }
  const leftInput = input[segment - 1]!
  const rightInput = input[segment]!
  const leftOutput = output[segment - 1]!
  const rightOutput = output[segment]!
  if (rightInput - leftInput === 0) return leftOutput
  const value =
    leftOutput + ((x - leftInput) / (rightInput - leftInput)) * (rightOutput - leftOutput)
  const coef = rightOutput >= leftOutput ? 1 : -1
  const beyond = (type: number) =>
    type === KERNEL_EXTRAPOLATION.identity
      ? x
      : type === KERNEL_EXTRAPOLATION.clamp
        ? coef * value < coef * leftOutput
          ? leftOutput
          : rightOutput
        : value
  if (coef * value < coef * leftOutput) return beyond(left)
  if (coef * value > coef * rightOutput) return beyond(right)
  return value
}

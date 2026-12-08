// the css keyframes leaf's pool layout (native/animation/motion.h kCssKeyframeHeader and stride)
const CSS_KEYFRAME_HEADER = 9
export const CSS_KEYFRAME_STRIDE = 6

function cubicBezierAxisAt(t: number, p1: number, p2: number): number {
  const u = 1 - t
  return 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t
}

// native/animation/bezier.h uses the same solver for core kernels.
export function sampleCubicBezierEasing(
  x: number,
  x1: number,
  y1: number,
  x2: number,
  y2: number,
): number {
  if (x <= 0) return 0
  if (x >= 1) return 1
  if (x1 === 1 / 3 && x2 === 2 / 3) return cubicBezierAxisAt(x, y1, y2)
  let lo = 0
  let hi = 1
  for (let i = 0; i < 20; i++) {
    const mid = (lo + hi) / 2
    if (cubicBezierAxisAt(mid, x1, x2) < x) lo = mid
    else hi = mid
  }
  return cubicBezierAxisAt((lo + hi) / 2, y1, y2)
}

// the header is start, duration, iterations (-1 is infinite), direction, fill,
// underlying value, paused local time, stops count, and paused flag.
export function sampleCSSKeyframes(pool: readonly number[], at: number, time: number) {
  const duration = pool[at + 1]!
  const iterations = pool[at + 2]!
  const direction = pool[at + 3]!
  const fill = pool[at + 4]!
  const elapsed = pool[at + 8] ? pool[at + 6]! : time - pool[at]!
  const count = pool[at + 7]!
  const before = elapsed < 0
  const after = iterations >= 0 && elapsed >= duration * iterations
  if ((before && !(fill & 1)) || (after && !(fill & 2))) return pool[at + 5]!
  const total = before ? 0 : after ? iterations : duration > 0 ? elapsed / duration : 0
  const completed = after && total > 0 && total % 1 === 0
  const iteration = Math.floor(total) - Number(completed)
  const reverse =
    ((direction & 1) !== 0) !== ((direction & 2) !== 0 && iteration % 2 === 1)
  const progress = completed ? 1 : total % 1
  const directed = reverse ? 1 - progress : progress
  const first = at + CSS_KEYFRAME_HEADER
  const last = first + CSS_KEYFRAME_STRIDE * (count - 1)
  let left = first
  while (
    left + CSS_KEYFRAME_STRIDE < last &&
    directed >= pool[left + CSS_KEYFRAME_STRIDE]!
  )
    left += CSS_KEYFRAME_STRIDE
  const right = left + CSS_KEYFRAME_STRIDE
  const local = (directed - pool[left]!) / (pool[right]! - pool[left]!)
  const x1 = pool[left + 2]!,
    y1 = pool[left + 3]!
  const x2 = pool[left + 4]!,
    y2 = pool[left + 5]!
  let eased: number
  if (x1 < 0) {
    const step = local * y1
    const beforeBoundary = (before && !reverse) || (after && reverse)
    const jump = Math.floor(step) + x2 - Number(beforeBoundary && Number.isInteger(step))
    eased = Math.max(0, Math.min(y2, jump)) / y2
  } else eased = sampleCubicBezierEasing(local, x1, y1, x2, y2)
  return pool[left + 1]! + (pool[right + 1]! - pool[left + 1]!) * eased
}

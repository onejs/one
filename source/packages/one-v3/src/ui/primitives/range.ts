import { observedBounds } from '../../platform/observedBounds'

// a value on a stepped range: snapping, percent of the range, neighbor limits
// for several thumbs, and the value under a pointer on a track

export function clamp(value: number, min: number, max: number) {
  return Math.min(Math.max(value, min), max)
}

// the digits after the point a number is written with, 1e-7 included
function decimals(value: number) {
  const [mantissa = '', exponent = '0'] = String(value).split('e')
  return Math.max(0, (mantissa.split('.')[1] ?? '').length - Number(exponent))
}

// snaps to the step grid that starts at `min`, without float noise
export function snapToStep(value: number, min: number, step: number) {
  const snapped = Math.round((value - min) / step) * step + min
  return Number(snapped.toFixed(Math.min(100, Math.max(decimals(step), decimals(min)))))
}

export function percentOf(value: number, min: number, max: number) {
  return max === min ? 0 : ((value - min) / (max - min)) * 100
}

// moves thumb `index` to `next`, kept `gap` from its neighbors so thumbs never cross
export function placeThumb(
  values: readonly number[],
  index: number,
  next: number,
  { min, max, gap }: { min: number; max: number; gap: number },
) {
  const low = index > 0 ? (values[index - 1] ?? min) + gap : min
  const high = index < values.length - 1 ? (values[index + 1] ?? max) - gap : max
  const placed = values.slice()
  placed[index] = clamp(next, low, high)
  return placed
}

// the thumb a press at `value` moves: the nearest, or the later of two equal
// ones when the press is past them so stacked thumbs can part
export function nearestThumb(values: readonly number[], value: number) {
  let best = 0
  values.forEach((current, index) => {
    const distance = Math.abs(current - value)
    const bestDistance = Math.abs((values[best] ?? 0) - value)
    if (distance < bestDistance || (distance === bestDistance && value > current)) {
      best = index
    }
  })
  return best
}

// the value under a pointer on `track`, measured as the press moves
export function valueAtPointer(
  track: HTMLElement,
  point: { clientX: number; clientY: number },
  {
    min,
    max,
    vertical,
    rtl,
  }: { min: number; max: number; vertical: boolean; rtl: boolean },
) {
  const box = observedBounds(track)
  if (!box || !(vertical ? box.height : box.width)) return
  const fraction = vertical
    ? (box.bottom - point.clientY) / box.height
    : rtl
      ? (box.right - point.clientX) / box.width
      : (point.clientX - box.left) / box.width
  return min + clamp(fraction, 0, 1) * (max - min)
}

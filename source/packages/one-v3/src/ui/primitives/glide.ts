import { animationsFinished } from './transitions'

export type Point = { x: number; y: number }

export function centerOf(element: Element): Point {
  return rectCenter(element.getBoundingClientRect())
}

export function rectCenter(
  rect: Pick<DOMRectReadOnly, 'left' | 'top' | 'width' | 'height'>,
): Point {
  return { x: rect.left + rect.width / 2, y: rect.top + rect.height / 2 }
}

const numbers = (value: string) =>
  value === 'none' ? [] : (value.match(/-?[\d.]+(?:e-?\d+)?/g) ?? []).map(Number)

// a popup's laid out box, its motion's translate, scale and transform undone
export function laidOutRect(element: HTMLElement) {
  return untransformedRect(
    element.getBoundingClientRect(),
    getComputedStyle(element),
    element.offsetWidth,
    element.offsetHeight,
  )
}

export function untransformedRect(
  rect: DOMRectReadOnly,
  style: CSSStyleDeclaration,
  width: number,
  height: number,
) {
  const [tx = 0, ty = 0] = numbers(style.translate)
  const [scaleX = 1, scaleY = scaleX] = numbers(style.scale)
  const m = numbers(style.transform)
  const [a = 1, d = 1, e = 0, f = 0] =
    m.length === 16 ? [m[0], m[5], m[12], m[13]] : [m[0], m[3], m[4], m[5]]
  const [ox = 0, oy = 0] = numbers(style.transformOrigin)
  return {
    left: rect.left - tx - scaleX * e - ox * (1 - scaleX * a),
    top: rect.top - ty - scaleY * f - oy * (1 - scaleY * d),
    width,
    height,
  }
}

// Base UI's `--transform-origin`: on the popup's edge facing the anchor, across
// from the anchor's center, or that center when they overlap
export function transformOrigin(element: HTMLElement, anchor: Element) {
  const { left, top, width, height } = laidOutRect(element)
  const a = anchor.getBoundingClientRect()
  const x = Math.min(Math.max(a.left + a.width / 2 - left, 0), width)
  const y = Math.min(Math.max(a.top + a.height / 2 - top, 0), height)
  const [originX, originY] =
    top >= a.bottom - 1
      ? [x, a.bottom - top]
      : top + height <= a.top + 1
        ? [x, a.top - top]
        : left >= a.right - 1
          ? [a.right - left, y]
          : left + width <= a.left + 1
            ? [a.left - left, y]
            : [a.left + a.width / 2 - left, a.top + a.height / 2 - top]
  element.style.setProperty('--transform-origin', `${originX}px ${originY}px`)
}

// a popup's place and size as drawn, read before it moves to another anchor, and
// its offset from the anchor it leaves
type GlideFrom = Point & { width: string; height: string; offset?: Point }

export function glideFrom(element: HTMLElement, anchor?: Element | null): GlideFrom {
  const style = getComputedStyle(element)
  const center = centerOf(element)
  const at = anchor && centerOf(anchor)
  return {
    ...center,
    width: style.width,
    height: style.height,
    offset: at ? { x: center.x - at.x, y: center.y - at.y } : undefined,
  }
}

const runs = new WeakMap<HTMLElement, number>()

// moves a popup that was just laid out at its new anchor back to where it was
// drawn, then lets go, so the app's css transition on `translate` carries it
// over. `--popup-width` and `--popup-height` hold the old size and then the new
// one while it moves, for css that animates `width: var(--popup-width, auto)`,
// and are removed once the motion ends
export function glide(
  element: HTMLElement,
  from: GlideFrom,
  anchor?: Element,
): Promise<boolean> {
  const run = (runs.get(element) ?? 0) + 1
  runs.set(element, run)
  const { style } = element
  const transition = style.transition
  style.transition = 'none'
  style.translate = 'none'
  style.removeProperty('--popup-width')
  style.removeProperty('--popup-height')
  const computed = getComputedStyle(element)
  const width = computed.width
  const height = computed.height
  style.setProperty('--popup-width', from.width)
  style.setProperty('--popup-height', from.height)
  // chrome lays a popup out against a new anchor in a scrolled container as if
  // unscrolled until its next frame, so a popup leaving another anchor starts from
  // the same offset at this one instead of where it reads as laid out
  const at = from.offset && anchor ? centerOf(anchor) : undefined
  const to =
    at && from.offset
      ? { x: at.x + from.offset.x, y: at.y + from.offset.y }
      : centerOf(element)
  style.translate = `${from.x - to.x}px ${from.y - to.y}px`
  void computed.translate
  style.transition = transition
  style.translate = ''
  style.setProperty('--popup-width', width)
  style.setProperty('--popup-height', height)
  return animationsFinished(element).then(() => {
    if (runs.get(element) !== run) return false
    style.removeProperty('--popup-width')
    style.removeProperty('--popup-height')
    return true
  })
}

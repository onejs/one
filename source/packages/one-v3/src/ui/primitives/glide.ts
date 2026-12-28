import type { PopupSide } from './popover'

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
  style: ReturnType<typeof getComputedStyle>,
  width: number,
  height: number,
) {
  const [tx = 0, ty = 0] = numbers(style.translate)
  const [scaleX = 1, scaleY = scaleX] = numbers(style.scale)
  const m = numbers(style.transform)
  const [a = 1, d = 1, e = 0, f = 0] =
    m.length === 16 ? [m[0], m[5], m[12], m[13]] : [m[0], m[3], m[4], m[5]]
  const [ox = 0, oy = 0] = numbers(style.transformOrigin)
  const left = rect.left - tx - scaleX * e - ox * (1 - scaleX * a)
  const top = rect.top - ty - scaleY * f - oy * (1 - scaleY * d)
  return {
    left,
    top,
    right: left + width,
    bottom: top + height,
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

// places an arrow on the popup's edge facing its trigger, clamped clear of
// rounded corners. reads both boxes synchronously so there is no async frame
// skew during a glide or initial open.
export function positionPopupArrow(
  popup: HTMLElement,
  trigger: Element,
  arrow: HTMLElement,
  side: PopupSide,
) {
  const style = getComputedStyle(popup)
  const rtl = style.direction === 'rtl'
  const inline = side === 'inline-start' || side === 'inline-end'
  const near =
    side === 'bottom' ? true : side === 'top' ? false : (side === 'inline-end') !== rtl
  const laidOut = laidOutRect(popup)
  const size = inline ? arrow.offsetHeight : arrow.offsetWidth
  // beforetoggle fires before :popover-open lays the popup out (0x0 box); skip
  // until the element has geometry so we never compute an offset against (0, 0).
  if (laidOut.width <= 0 || laidOut.height <= 0 || size <= 0) return
  const center = rectCenter(laidOut)
  const target = centerOf(trigger)
  const offset = inline ? target.y - center.y : target.x - center.x
  const corner = (vertical: 'top' | 'bottom', horizontal: 'left' | 'right') =>
    parseFloat(style.getPropertyValue(`border-${vertical}-${horizontal}-radius`)) || 0
  const start = inline
    ? corner('top', near ? 'left' : 'right')
    : corner(near ? 'top' : 'bottom', 'left')
  const end = inline
    ? corner('bottom', near ? 'left' : 'right')
    : corner(near ? 'top' : 'bottom', 'right')
  for (const inset of ['top', 'right', 'bottom', 'left'])
    arrow.style.removeProperty(inset)
  arrow.style.setProperty(
    inline ? 'top' : 'left',
    `clamp(${start}px, calc(50% + ${offset - size / 2}px), calc(100% - ${size + end}px))`,
  )
  arrow.style.setProperty(
    inline ? (near ? 'left' : 'right') : near ? 'top' : 'bottom',
    '0',
  )
  const half = near ? '-50%' : '50%'
  arrow.style.setProperty('position', 'absolute')
  arrow.style.setProperty('rotate', '45deg')
  arrow.style.setProperty('translate', inline ? `${half} 0` : `0 ${half}`)
  arrow.style.removeProperty('visibility')
}

// a popup's place and size as drawn, read before it moves to another anchor, and
// its offset from the anchor it leaves
export type GlideFrom = Point & { width: string; height: string; offset?: Point }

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

function splitCssList(value: string): string[] {
  const parts: string[] = []
  let depth = 0
  let start = 0
  for (let i = 0; i < value.length; i++) {
    const ch = value[i]
    if (ch === '(') depth += 1
    else if (ch === ')') depth = Math.max(0, depth - 1)
    else if (ch === ',' && depth === 0) {
      parts.push(value.slice(start, i).trim())
      start = i + 1
    }
  }
  const tail = value.slice(start).trim()
  if (tail) parts.push(tail)
  return parts
}

function parseDurationMs(value: string | undefined): number {
  if (!value) return 0
  const trimmed = value.trim()
  if (trimmed.endsWith('ms')) return parseFloat(trimmed) || 0
  if (trimmed.endsWith('s')) return (parseFloat(trimmed) || 0) * 1000
  return 0
}

function transitionSpec(
  computed: ReturnType<typeof getComputedStyle>,
  property: string,
): { duration: number; easing: string } | null {
  const props = splitCssList(computed.transitionProperty)
  if (props.length === 0) return null
  const index = props.lastIndexOf(property)
  const match = index >= 0 ? index : props.lastIndexOf('all')
  if (match < 0) return null
  const durations = splitCssList(computed.transitionDuration)
  const easings = splitCssList(computed.transitionTimingFunction)
  const duration = parseDurationMs(durations[match % durations.length])
  if (duration <= 0) return null
  const easing = easings[match % easings.length] || 'ease'
  return { duration, easing }
}

const runs = new WeakMap<HTMLElement, number>()
const activeGlides = new WeakMap<HTMLElement, Animation[]>()

// glides a popup laid out at its new anchor from where it was drawn, using
// WAAPI with the duration and curve declared on the element's CSS transitions
// so repeated handovers animate reliably in both Chromium and WebKit.
export function glide(
  element: HTMLElement,
  from: GlideFrom,
  anchor?: Element,
): Promise<boolean> {
  const run = (runs.get(element) ?? 0) + 1
  runs.set(element, run)
  const prior = activeGlides.get(element)
  if (prior) {
    for (const animation of prior) animation.cancel()
    activeGlides.delete(element)
  }
  const { style } = element
  style.removeProperty('--popup-width')
  style.removeProperty('--popup-height')
  const computed = getComputedStyle(element)
  const width = computed.width
  const height = computed.height
  // chrome lays a popup out against a new anchor in a scrolled container as if
  // unscrolled until its next frame, so a popup leaving another anchor starts from
  // the same offset at this one instead of where it reads as laid out
  const at = from.offset && anchor ? centerOf(anchor) : undefined
  const to =
    at && from.offset
      ? { x: at.x + from.offset.x, y: at.y + from.offset.y }
      : centerOf(element)
  const dx = from.x - to.x
  const dy = from.y - to.y
  const animations: Animation[] = []
  if (typeof element.animate === 'function') {
    const moveSpec = transitionSpec(computed, 'translate')
    if (moveSpec && (Math.abs(dx) > 0.5 || Math.abs(dy) > 0.5)) {
      animations.push(
        element.animate(
          [{ translate: `${dx}px ${dy}px` }, { translate: '0px 0px' }],
          moveSpec,
        ),
      )
    }
    const widthSpec = transitionSpec(computed, 'width')
    if (widthSpec && from.width !== width) {
      animations.push(element.animate([{ width: from.width }, { width }], widthSpec))
    }
    const heightSpec = transitionSpec(computed, 'height')
    if (heightSpec && from.height !== height) {
      animations.push(element.animate([{ height: from.height }, { height }], heightSpec))
    }
  }
  if (animations.length === 0) return Promise.resolve(true)
  activeGlides.set(element, animations)
  return Promise.allSettled(animations.map((animation) => animation.finished)).then(
    () => {
      if (runs.get(element) !== run) return false
      activeGlides.delete(element)
      return true
    },
  )
}

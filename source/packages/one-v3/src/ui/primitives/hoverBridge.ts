function inRect(x: number, y: number, rect: DOMRectReadOnly, pad = 2) {
  return (
    x >= rect.left - pad &&
    x <= rect.right + pad &&
    y >= rect.top - pad &&
    y <= rect.bottom + pad
  )
}

function inTrapezoidY(
  x: number,
  y: number,
  top: DOMRectReadOnly,
  bottom: DOMRectReadOnly,
) {
  if (y < top.bottom || y > bottom.top) return false
  const span = bottom.top - top.bottom
  const t = span > 0 ? (y - top.bottom) / span : 0.5
  const left = top.left + (bottom.left - top.left) * t - 2
  const right = top.right + (bottom.right - top.right) * t + 2
  return x >= left && x <= right
}

function inTrapezoidX(
  x: number,
  y: number,
  leftRect: DOMRectReadOnly,
  rightRect: DOMRectReadOnly,
) {
  if (x < leftRect.right || x > rightRect.left) return false
  const span = rightRect.left - leftRect.right
  const t = span > 0 ? (x - leftRect.right) / span : 0.5
  const top = leftRect.top + (rightRect.top - leftRect.top) * t - 2
  const bottom = leftRect.bottom + (rightRect.bottom - leftRect.bottom) * t + 2
  return y >= top && y <= bottom
}

function inBridge(x: number, y: number, rects: readonly DOMRectReadOnly[]) {
  if (rects.some((rect) => inRect(x, y, rect))) return true
  const a = rects[0]
  const b = rects[1]
  if (!a || !b) return false
  if (b.top >= a.bottom) return inTrapezoidY(x, y, a, b)
  if (a.top >= b.bottom) return inTrapezoidY(x, y, b, a)
  if (b.left >= a.right) return inTrapezoidX(x, y, a, b)
  if (a.left >= b.right) return inTrapezoidX(x, y, b, a)
  return false
}

// floating ui's safePolygon: the trigger, its popup, and the trapezoid corridor
// spanning their facing edges (never neighboring buttons beside the trigger).
// `onLeave` runs once the pointer leaves that corridor, clicks outside, leaves
// the window, or the window loses focus. the rects are read on every move, as a
// popup scaling in or a page scrolling under the pointer moves them. returns the cleanup.
export function trackHoverBridge(
  elements: ReadonlyArray<Element | null>,
  // the leave that starts the bridge, which went nowhere when the pointer left the window
  leaving: { relatedTarget: EventTarget | null; clientX?: number; clientY?: number },
  onLeave: () => void,
): () => void {
  const target = leaving.relatedTarget
  if (!target) {
    onLeave()
    return () => {}
  }
  const isMember = (node: EventTarget | null) =>
    node instanceof Node && elements.some((element) => element?.contains(node))
  let point: Point | undefined
  const observer = new IntersectionObserver((entries) => {
    observer.disconnect()
    if (
      point &&
      !inBridge(
        point.x,
        point.y,
        entries.map((entry) => entry.boundingClientRect),
      )
    )
      leave()
  })
  const sample = (target: EventTarget | null, x: number, y: number) => {
    point = isMember(target) ? undefined : { x, y }
    if (point) for (const element of elements) if (element) observer.observe(element)
  }
  const stop = () => {
    observer.disconnect()
    point = undefined
    document.removeEventListener('pointermove', move)
    document.removeEventListener('pointerdown', down, true)
    document.removeEventListener('pointerout', out)
    window.removeEventListener('blur', leave)
  }
  const leave = () => {
    stop()
    onLeave()
  }
  const move = (event: PointerEvent) => {
    sample(event.target, event.clientX, event.clientY)
  }
  const down = (event: PointerEvent) => {
    if (!isMember(event.target)) leave()
  }
  const out = (event: PointerEvent) => {
    if (!event.relatedTarget) leave()
  }
  document.addEventListener('pointermove', move)
  document.addEventListener('pointerdown', down, true)
  document.addEventListener('pointerout', out)
  window.addEventListener('blur', leave)
  if (typeof leaving.clientX === 'number' && typeof leaving.clientY === 'number')
    sample(target, leaving.clientX, leaving.clientY)
  return stop
}

type Point = { x: number; y: number }

const side = (p: Point, a: Point, b: Point) =>
  (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)

export function createTimer() {
  let timer: number | undefined
  const cancel = () => clearTimeout(timer)
  return {
    start: (run: () => void, ms: number) => {
      cancel()
      timer = window.setTimeout(run, ms)
    },
    cancel,
  }
}

// floating ui's safePolygon stops waiting once the pointer rests this long short of the popup
export const AIM_REST_MS = 40

// safePolygon's aim: inside the triangle to the submenu's near edge, and faster than
// 0.1px/ms when the caller passes the time
export function aimAt(from: Point & { timeStamp: number }, submenu: Element) {
  let rect: DOMRectReadOnly | undefined
  const observer = new IntersectionObserver(([entry]) => {
    rect = entry?.boundingClientRect
    observer.disconnect()
  })
  observer.observe(submenu)
  let last = { x: from.x, y: from.y, t: from.timeStamp }
  return (x: number, y: number, t?: number) => {
    if (!rect) return true
    const toRight = from.x <= rect.left + rect.width / 2
    const edge = toRight ? rect.left : rect.right
    const apex = { x: from.x + (toRight ? -1 : 1), y: from.y }
    const top = { x: edge, y: rect.top }
    const bottom = { x: edge, y: rect.bottom }
    const elapsed = t === undefined ? 0 : t - last.t
    const slow = elapsed > 0 && Math.hypot(x - last.x, y - last.y) < elapsed * 0.1
    if (t !== undefined) last = { x, y, t }
    const p = { x, y }
    const [d1, d2, d3] = [side(p, apex, top), side(p, top, bottom), side(p, bottom, apex)]
    const inside = !((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0))
    return inside && !slow
  }
}

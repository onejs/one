function inRect(x: number, y: number, rect: DOMRect, pad = 2) {
  return (
    x >= rect.left - pad &&
    x <= rect.right + pad &&
    y >= rect.top - pad &&
    y <= rect.bottom + pad
  )
}

function inTrapezoidY(x: number, y: number, top: DOMRect, bottom: DOMRect) {
  if (y < top.bottom || y > bottom.top) return false
  const span = bottom.top - top.bottom
  const t = span > 0 ? (y - top.bottom) / span : 0.5
  const left = top.left + (bottom.left - top.left) * t - 2
  const right = top.right + (bottom.right - top.right) * t + 2
  return x >= left && x <= right
}

function inTrapezoidX(x: number, y: number, leftRect: DOMRect, rightRect: DOMRect) {
  if (x < leftRect.right || x > rightRect.left) return false
  const span = rightRect.left - leftRect.right
  const t = span > 0 ? (x - leftRect.right) / span : 0.5
  const top = leftRect.top + (rightRect.top - leftRect.top) * t - 2
  const bottom = leftRect.bottom + (rightRect.bottom - leftRect.bottom) * t + 2
  return y >= top && y <= bottom
}

function inBridge(x: number, y: number, rects: readonly DOMRect[]) {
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
  const rects = () =>
    elements.flatMap((element) => (element ? [element.getBoundingClientRect()] : []))
  const isMember = (node: EventTarget | null) =>
    node instanceof Node && elements.some((element) => element?.contains(node))
  if (
    !isMember(target) &&
    typeof leaving.clientX === 'number' &&
    typeof leaving.clientY === 'number' &&
    !inBridge(leaving.clientX, leaving.clientY, rects())
  ) {
    onLeave()
    return () => {}
  }
  const stop = () => {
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
    if (!isMember(event.target) && !inBridge(event.clientX, event.clientY, rects()))
      leave()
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
  return stop
}

type Point = { x: number; y: number }

const side = (p: Point, a: Point, b: Point) =>
  (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)

// safePolygon's aim: inside the triangle to the submenu's near edge, faster than 0.1px/ms
export function aimAt(from: Point & { timeStamp: number }, submenu: Element) {
  const rect = submenu.getBoundingClientRect()
  const toRight = from.x <= rect.left + rect.width / 2
  const edge = toRight ? rect.left : rect.right
  const apex = { x: from.x + (toRight ? -1 : 1), y: from.y }
  const top = { x: edge, y: rect.top }
  const bottom = { x: edge, y: rect.bottom }
  let last = { x: from.x, y: from.y, t: from.timeStamp }
  return (x: number, y: number, t: number) => {
    const elapsed = t - last.t
    const slow = elapsed > 0 && Math.hypot(x - last.x, y - last.y) < elapsed * 0.1
    last = { x, y, t }
    const p = { x, y }
    const [d1, d2, d3] = [side(p, apex, top), side(p, top, bottom), side(p, bottom, apex)]
    const inside = !((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0))
    return inside && !slow
  }
}

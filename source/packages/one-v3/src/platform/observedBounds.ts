// sample on mount, layout changes and input. re-observing requests the next
// painted box even when a moving target stays entirely inside the viewport.
// nothing reports an element that content or a transform moved, so a press reads its box.
const users = new Map<Element, number>()
const boxes = new WeakMap<Element, DOMRectReadOnly>()
let samples: IntersectionObserver
let sizes: ResizeObserver

function refresh() {
  for (const element of users.keys()) samples.observe(element)
}

function press(event: PointerEvent) {
  for (const target of event.composedPath())
    if (target instanceof Element && users.has(target))
      // oxlint-disable-next-line react-ui/no-bcr-call -- once a press, and only the current box is right
      boxes.set(target, target.getBoundingClientRect())
}

export function observeBounds(element: Element | null) {
  if (!element) return
  if (!users.size) {
    samples ??= new IntersectionObserver((entries) => {
      for (const entry of entries) {
        samples.unobserve(entry.target)
        boxes.set(entry.target, entry.boundingClientRect)
      }
    })
    sizes ??= new ResizeObserver((entries) => {
      for (const entry of entries) samples.observe(entry.target)
    })
    window.addEventListener('scroll', refresh, true)
    window.addEventListener('resize', refresh)
    window.addEventListener('pointerdown', press, true)
  }
  users.set(element, (users.get(element) ?? 0) + 1)
  samples.observe(element)
  sizes.observe(element)
  return () => {
    const count = users.get(element)
    if (count && count > 1) {
      users.set(element, count - 1)
      return
    }
    users.delete(element)
    boxes.delete(element)
    samples.unobserve(element)
    sizes.unobserve(element)
    if (!users.size) {
      window.removeEventListener('scroll', refresh, true)
      window.removeEventListener('resize', refresh)
      window.removeEventListener('pointerdown', press, true)
    }
  }
}

export function observedBounds(element: Element) {
  if (users.has(element)) samples.observe(element)
  return boxes.get(element)
}

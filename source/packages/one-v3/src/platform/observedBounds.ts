// sample on mount, layout changes and input. re-observing requests the next
// painted box even when a moving target stays entirely inside the viewport.
const users = new Map<Element, number>()
const boxes = new WeakMap<Element, DOMRectReadOnly>()
let samples: IntersectionObserver
let sizes: ResizeObserver

function refresh() {
  for (const element of users.keys()) samples.observe(element)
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
    }
  }
}

export function observedBounds(element: Element) {
  if (users.has(element)) samples.observe(element)
  return boxes.get(element)
}

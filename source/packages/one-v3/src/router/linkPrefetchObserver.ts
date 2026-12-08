import { prefetchTargets } from './linkPrefetch'
import type { Location } from './navigation'

export function observePrefetchLinks(
  mode: 'viewport' | 'intent',
  target: (link: HTMLElement) => Location | undefined,
  prefetch: (location: Location | undefined) => void,
  listener: AddEventListenerOptions,
  initialPointer?: PointerEvent,
) {
  const observed = new Set<HTMLElement>()
  const visible = new Map<HTMLElement, DOMRectReadOnly>()
  type PointerIntent = {
    clientX: number
    clientY: number
    movementX: number
    movementY: number
    direction: number
  }
  let rectsStale = false
  let pendingIntent: PointerIntent | undefined = initialPointer && {
    clientX: initialPointer.clientX,
    clientY: initialPointer.clientY,
    movementX: initialPointer.movementX,
    movementY: initialPointer.movementY,
    direction: Math.hypot(initialPointer.movementX, initialPointer.movementY),
  }
  function evaluateIntent({
    clientX,
    clientY,
    movementX,
    movementY,
    direction,
  }: PointerIntent) {
    let candidate: Location | undefined
    let closest = 500
    for (const [link, rect] of visible) {
      const x = rect.left + rect.width / 2 - clientX
      const y = rect.top + rect.height / 2 - clientY
      const along = (x * movementX + y * movementY) / direction
      const across = Math.abs(x * movementY - y * movementX) / direction
      const score = along + 5 * across
      if (along <= 0 || across > 30 + rect.height / 2 || score >= closest) continue
      const location = target(link)
      if (!location) continue
      candidate = location
      closest = score
    }
    if (candidate) prefetch(candidate)
  }
  const intersection = new IntersectionObserver(
    (entries) => {
      for (const { target: link, isIntersecting, boundingClientRect } of entries) {
        if (!(link instanceof HTMLElement) || !observed.has(link)) continue
        if (!isIntersecting) visible.delete(link)
        else if (mode === 'viewport') prefetch(target(link))
        else visible.set(link, boundingClientRect)
      }
      if (pendingIntent) {
        const intent = pendingIntent
        pendingIntent = undefined
        evaluateIntent(intent)
      }
    },
    { threshold: mode === 'viewport' ? 0.5 : 0 },
  )
  let scanFrame = 0
  function scan() {
    scanFrame = 0
    for (const link of observed) {
      if (link.isConnected) continue
      observed.delete(link)
      visible.delete(link)
      intersection.unobserve(link)
    }
    for (const link of document.querySelectorAll<HTMLElement>(prefetchTargets)) {
      if (observed.has(link)) continue
      observed.add(link)
      intersection.observe(link)
    }
    if (visible.size > 0) rectsStale = true
  }
  scan()
  function scheduleScan() {
    if (!scanFrame) scanFrame = requestAnimationFrame(scan)
  }
  const links = new MutationObserver((records) => {
    for (const record of records) {
      for (const node of record.addedNodes) {
        if (node instanceof Element) {
          scheduleScan()
          return
        }
      }
      for (const node of record.removedNodes) {
        if (node instanceof Element) {
          scheduleScan()
          return
        }
      }
    }
  })
  links.observe(document.body, { subtree: true, childList: true })

  let intentFrame = 0
  if (mode === 'intent') {
    const markStale = () => {
      rectsStale = true
    }
    window.addEventListener('resize', markStale, listener)
    document.addEventListener('scroll', markStale, { ...listener, capture: true })
    document.addEventListener(
      'pointermove',
      (event) => {
        if (intentFrame || pendingIntent || event.pointerType !== 'mouse') return
        const { clientX, clientY, movementX, movementY } = event
        const direction = Math.hypot(movementX, movementY)
        if (direction < 8) return
        const intent: PointerIntent = {
          clientX,
          clientY,
          movementX,
          movementY,
          direction,
        }
        if (rectsStale) {
          rectsStale = false
          let refreshing = false
          for (const link of visible.keys()) {
            if (!link.isConnected) {
              visible.delete(link)
              continue
            }
            if (!target(link)) continue
            intersection.unobserve(link)
            intersection.observe(link)
            refreshing = true
          }
          if (refreshing) pendingIntent = intent
          return
        }
        intentFrame = requestAnimationFrame(() => {
          intentFrame = 0
          evaluateIntent(intent)
        })
      },
      listener,
    )
  }
  return () => {
    pendingIntent = undefined
    intersection.disconnect()
    links.disconnect()
    cancelAnimationFrame(scanFrame)
    cancelAnimationFrame(intentFrame)
  }
}

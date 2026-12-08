import { useCallback, useLayoutEffect, useRef } from 'react'

export type PopoverAnchor = HTMLElement | { getBoundingClientRect(): DOMRect }

export function usePopoverAnchor(anchor: PopoverAnchor | null | undefined) {
  const proxy = useRef<HTMLElement>(null)
  const element =
    typeof HTMLElement !== 'undefined' && anchor instanceof HTMLElement ? anchor : null
  const virtual = element ? null : anchor

  const update = useCallback(() => {
    const element = proxy.current
    if (!virtual || !element) return
    const { getBoundingClientRect } = virtual
    const { left, top, width, height } = getBoundingClientRect.call(virtual)
    if (![left, top, width, height].every(Number.isFinite)) return
    element.style.left = `${left}px`
    element.style.top = `${top}px`
    element.style.width = `${Math.max(width, 1)}px`
    element.style.height = `${Math.max(height, 1)}px`
  }, [virtual])

  useLayoutEffect(update)
  useLayoutEffect(() => {
    if (!virtual) return
    window.addEventListener('resize', update)
    window.addEventListener('scroll', update, true)
    return () => {
      window.removeEventListener('resize', update)
      window.removeEventListener('scroll', update, true)
    }
  }, [virtual, update])
  const resolve = useCallback(() => element ?? proxy.current, [element])
  return {
    resolve,
    node: virtual ? (
      <span
        ref={proxy}
        aria-hidden
        style={{ position: 'fixed', opacity: 0, pointerEvents: 'none' }}
      />
    ) : null,
  }
}

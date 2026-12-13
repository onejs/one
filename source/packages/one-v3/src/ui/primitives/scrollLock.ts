import { useLayoutEffect } from 'react'

// one lock for every open modal dialog and popup, as Base UI's: the body becomes
// the page's scroller, held at its offset, and the root keeps any scrollbar it
// showed, so nothing behind shifts. a styled scrollbar reserves no gutter once
// hidden, so `scrollbar-gutter` cannot do this. nested locks release in any
// order, and only the properties the lock set are given back
let pageLocks = 0
let unlockPage = () => {}

function setStyles(element: HTMLElement, styles: Record<string, string>) {
  const { style } = element
  const saved = Object.keys(styles).map((property): [string, string, string] => [
    property,
    style.getPropertyValue(property),
    style.getPropertyPriority(property),
  ])
  for (const [property, value] of Object.entries(styles))
    style.setProperty(property, value)
  return () => {
    for (const [property, value, priority] of saved)
      if (value) style.setProperty(property, value, priority)
      else style.removeProperty(property)
    if (!style.length) element.removeAttribute('style')
  }
}

export function lockPage() {
  if (pageLocks++ === 0) {
    const html = document.documentElement
    const body = document.body
    const { scrollX, scrollY } = window
    const barX = innerWidth - html.clientWidth
    const barY = innerHeight - html.clientHeight
    // on scrollbar-less viewports at scroll origin (mobile web), locking html
    // alone avoids forcing WebKit to re-layer and re-rasterize the entire body
    if (barX === 0 && barY === 0 && scrollX === 0 && scrollY === 0) {
      const restoreHtml = setStyles(html, {
        overflow: 'hidden',
        'overscroll-behavior': 'none',
      })
      unlockPage = restoreHtml
    } else {
      const margin = getComputedStyle(body)
      const marginX = parseFloat(margin.marginLeft) + parseFloat(margin.marginRight)
      const marginY = parseFloat(margin.marginTop) + parseFloat(margin.marginBottom)
      const restoreHtml = setStyles(html, {
        'overflow-x': barY > 0 ? 'scroll' : 'hidden',
        'overflow-y': barX > 0 ? 'scroll' : 'hidden',
        'scroll-behavior': 'auto',
      })
      const restoreBody = setStyles(body, {
        position: 'relative',
        'box-sizing': 'border-box',
        overflow: 'hidden',
        width: `calc(100vw - ${marginX + barX}px)`,
        height: `calc(100dvh - ${marginY + barY}px)`,
      })
      body.scrollTo(scrollX, scrollY)
      unlockPage = () => {
        restoreBody()
        window.scrollTo(scrollX, scrollY)
        restoreHtml()
      }
    }
  }
  let held = true
  return () => {
    if (!held) return
    held = false
    if (--pageLocks === 0) unlockPage()
  }
}

export function useScrollLock(active: boolean) {
  useLayoutEffect(() => (active ? lockPage() : undefined), [active])
}

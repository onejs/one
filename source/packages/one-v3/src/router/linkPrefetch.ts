import { withoutBasePath } from './webBasePath'
import type { Location } from './navigation'
import type { NavigationSession } from './navigationSession'
import type { AppRuntime } from './routeRoot'

// a link, or any other control that names the route it opens, as a tab bar item does
export const prefetchTargets = 'a[href],[data-one-prefetch]'

function localHref(link: HTMLElement) {
  if (
    (link instanceof HTMLAnchorElement &&
      ((link.target && link.target !== '_self') ||
        link.hasAttribute('download') ||
        link.relList.contains('external'))) ||
    link.getAttribute('aria-disabled') === 'true' ||
    link.dataset.onePrefetch === ''
  )
    return
  const href = link.dataset.onePrefetch ?? link.getAttribute('href')
  if (!href || (!href.startsWith('/') && !href.startsWith(window.location.origin))) return
  const url = new URL(href, window.location.href)
  if (url.origin === window.location.origin)
    return withoutBasePath(url.pathname + url.search)
}

export function connectLinkPrefetch(
  navigation: NavigationSession,
  runtime: Pick<AppRuntime, 'loaders' | 'preload'>,
  mode = 'intent',
) {
  if (mode === 'false') return () => {}
  const controller = new AbortController()
  const listener = { passive: true, signal: controller.signal }
  const targets = new WeakMap<HTMLElement, { href: string; location?: Location }>()
  function target(link: HTMLElement) {
    const href = localHref(link)
    if (!href) return
    let resolved = targets.get(link)
    if (resolved?.href !== href) {
      resolved = { href, location: navigation.resolve(href) }
      targets.set(link, resolved)
    }
    const location = resolved.location
    if (location?.match && !runtime.loaders.isPrepared(location)) return location
  }
  function prefetch(location: Location | undefined) {
    if (location) void runtime.preload(location, false).catch(() => {})
  }
  if (mode !== 'viewport') {
    // a touch reaches mouseover only as it lifts, so a press starts preparing at touch down
    for (const type of ['mouseover', 'pointerdown'])
      document.addEventListener(
        type,
        (event) => {
          const link =
            event.target instanceof Element && event.target.closest(prefetchTargets)
          if (link instanceof HTMLElement) prefetch(target(link))
        },
        listener,
      )
  }

  let stopObserving: (() => void) | undefined
  function startObserving(mode: 'viewport' | 'intent', initialPointer?: PointerEvent) {
    void import('./linkPrefetchObserver').then(
      ({ observePrefetchLinks }) => {
        if (controller.signal.aborted) return
        stopObserving = observePrefetchLinks(
          mode,
          target,
          prefetch,
          listener,
          initialPointer,
        )
      },
      () => {},
    )
  }
  if (mode === 'viewport') startObserving(mode)
  if (mode === 'intent') {
    const startOnPointer = (event: PointerEvent) => {
      if (
        event.pointerType !== 'mouse' ||
        Math.hypot(event.movementX, event.movementY) < 8
      )
        return
      document.removeEventListener('pointermove', startOnPointer)
      startObserving(mode, event)
    }
    document.addEventListener('pointermove', startOnPointer, listener)
  }
  return () => {
    controller.abort()
    stopObserving?.()
  }
}

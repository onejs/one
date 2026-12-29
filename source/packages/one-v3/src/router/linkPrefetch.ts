import { withoutBasePath } from './webBasePath'
import type { Location } from './navigation'
import type { NavigationSession } from './navigationSession'
import type { AppRuntime } from './routeRoot'

// a link, or any other control that names the route it opens, as a tab bar item does
export const prefetchTargets = 'a[href],[data-one-prefetch]'

export type PrefetchTarget = {
  href: string
  location: Location
  mode: 'code' | 'prefetch'
}

function localHref(link: HTMLElement, hint: string | undefined) {
  if (
    (link instanceof HTMLAnchorElement &&
      ((link.target && link.target !== '_self') ||
        link.hasAttribute('download') ||
        link.relList.contains('external'))) ||
    link.getAttribute('aria-disabled') === 'true' ||
    hint === ''
  )
    return
  const href =
    hint && hint !== 'code' ? hint : link.dataset.oneLink || link.getAttribute('href')
  if (!href || (!href.startsWith('/') && !href.startsWith(window.location.origin))) return
  const url = new URL(href, window.location.href)
  if (url.origin === window.location.origin)
    return withoutBasePath(url.pathname + url.search)
}

export function connectLinkPrefetch(
  navigation: NavigationSession,
  runtime: Pick<AppRuntime, 'loaders' | 'modules' | 'preload'>,
  mode = 'intent',
) {
  if (mode === 'false') return () => {}
  const controller = new AbortController()
  const listener = { passive: true, signal: controller.signal }
  const targets = new WeakMap<HTMLElement, PrefetchTarget>()
  const browser: Navigator & { connection?: { saveData?: boolean } } = navigator
  function target(link: HTMLElement) {
    const hint = link.dataset.onePrefetch
    const code = hint === 'code'
    if (code && browser.connection?.saveData) return
    const href = localHref(link, hint)
    if (!href) return
    let resolved = targets.get(link)
    const mode = code ? 'code' : 'prefetch'
    if (resolved?.href !== href || resolved.mode !== mode) {
      const location = navigation.resolve(href)
      if (!location?.match) return
      resolved = { href, location, mode }
      targets.set(link, resolved)
    }
    const { location } = resolved
    if (code) {
      if (location.match && runtime.modules.getPreloaded(location.match.route)) return
    } else if (runtime.loaders.isPrepared(location)) return
    return resolved
  }
  function prefetch(link: PrefetchTarget | undefined) {
    if (link) void runtime.preload(link.location, link.mode).catch(() => {})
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

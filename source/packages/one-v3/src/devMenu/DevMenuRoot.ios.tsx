import { notifyReactRenderError } from '@one/runtime/web/react-client'
import { Component, lazy, Suspense } from 'react'
import { devMenuEnabled, useDevMenuOptions } from './config'
import { recordDevError } from './errors'
import { getDevMenuOverlay, type DevMenuOverlayComponent } from './overlaySlot'
import type { ReactNode } from 'react'

let DefaultOverlay: DevMenuOverlayComponent | null = null
// keep the NODE_ENV guard as a standalone braced `if` so contrast-bundler
// strips DevMenuOverlay and its platform services from production bundles.
if (process.env.NODE_ENV !== 'production') {
  if (process.env.PEACH_DEV_MENU !== '0') {
    DefaultOverlay = lazy(() =>
      import('./DevMenuOverlay.ios').then(({ DevMenuOverlay }) => ({
        default: DevMenuOverlay,
      })),
    )
  }
}

// keeps the menu alive when the app's own tree throws during render
class AppBoundary extends Component<{ children: ReactNode }, { failed: boolean }> {
  state = { failed: false }
  static getDerivedStateFromError() {
    return { failed: true }
  }
  componentDidCatch(error: unknown) {
    recordDevError(error)
    // dev menu keeps its overlay alive, but the app itself crashed uncaught
    notifyReactRenderError?.(error, false)
  }
  render() {
    return this.state.failed ? null : this.props.children
  }
}

function ActiveDevMenuRoot({
  children,
  route,
}: {
  children: ReactNode
  route: () => string
}) {
  const options = useDevMenuOptions()
  const Overlay = getDevMenuOverlay() ?? DefaultOverlay
  if (!Overlay || !devMenuEnabled(options)) return children
  // the app sits outside the overlay's boundary: a lazy overlay suspending around it
  // would hide the first screen until react's fallback throttle passes
  return (
    <>
      <AppBoundary>{children}</AppBoundary>
      <Suspense fallback={null}>
        <Overlay route={route} />
      </Suspense>
    </>
  )
}

export function DevMenuRoot(props: { children: ReactNode; route: () => string }) {
  return process.env.PEACH_DEV_MENU === '0' ? (
    props.children
  ) : (
    <ActiveDevMenuRoot {...props} />
  )
}

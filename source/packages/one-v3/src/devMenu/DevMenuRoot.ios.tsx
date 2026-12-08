import { lazy, Suspense } from 'react'
import { devMenuEnabled, useDevMenuOptions } from './config'
import { getDevMenuOverlay } from './overlaySlot'
import type { ReactNode } from 'react'

const DefaultOverlay =
  process.env.NODE_ENV !== 'production' && process.env.PEACH_DEV_MENU !== '0'
    ? lazy(() =>
        import('./DevMenuOverlay.ios').then(({ DevMenuOverlay }) => ({
          default: DevMenuOverlay,
        })),
      )
    : null

function ActiveDevMenuRoot({
  children,
  route,
}: {
  children: ReactNode
  route: () => string
}) {
  const options = useDevMenuOptions()
  const Overlay = DefaultOverlay ?? getDevMenuOverlay()
  if (!Overlay || !devMenuEnabled(options)) return children
  return (
    <Suspense fallback={null}>
      <Overlay route={route}>{children}</Overlay>
    </Suspense>
  )
}

export function DevMenuRoot(props: { children: ReactNode; route: () => string }) {
  return process.env.PEACH_DEV_MENU === '0' ? (
    props.children
  ) : (
    <ActiveDevMenuRoot {...props} />
  )
}

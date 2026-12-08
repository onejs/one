import { OverlayPortal, OverlayPortalHost } from '@one/runtime/native/overlay-portal'
import type { CSSProperties, ReactNode } from 'react'

type PortalLayout = { style?: CSSProperties; children?: ReactNode }

export const Portal: (
  props: PortalLayout & { hostName?: string; name?: string },
) => ReactNode = OverlayPortal

export const PortalHost: (props: PortalLayout & { name: string }) => ReactNode =
  OverlayPortalHost

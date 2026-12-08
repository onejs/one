import { use, useMemo } from 'react'
import {
  DesktopWindow,
  useDesktopWindowState,
  useDesktopWindowWidthAtLeast,
} from '../desktop/runtime'
import {
  useWindowSize as useDeviceWindowSize,
  useWindowWidthAtLeast as useDeviceWindowWidthAtLeast,
} from './windowSize.native'

export function useWindowSize() {
  const state = useDesktopWindowState(use(DesktopWindow))
  const device = useDeviceWindowSize()
  const width = state?.size[0] ?? device.width
  const height = state?.size[1] ?? device.height
  return useMemo(() => ({ width, height }), [width, height])
}

export function useWindowWidthAtLeast(breakpoint: number, enabled = true): boolean {
  const desktopWide = useDesktopWindowWidthAtLeast(
    use(DesktopWindow),
    breakpoint,
    enabled,
  )
  const deviceWide = useDeviceWindowWidthAtLeast(
    breakpoint,
    enabled && desktopWide === undefined,
  )
  if (!enabled) return false
  return desktopWide ?? deviceWide
}

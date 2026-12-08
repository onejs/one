import { useSystemScheme } from '../platform/color/scheme.ui.android'
import { useWindowWidthAtLeast } from '../platform/windowSize.native'

export function useCodeDark(): boolean {
  return useSystemScheme() === 'dark'
}

export function useCodeWideViewport(breakpoint: number, enabled: boolean): boolean {
  return useWindowWidthAtLeast(breakpoint, enabled)
}

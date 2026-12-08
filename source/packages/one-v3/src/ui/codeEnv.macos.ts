import { useSystemScheme } from '../platform/desktopServices'
import { useWindowWidthAtLeast } from '../platform/windowSize.ios'

export function useCodeDark(): boolean {
  return useSystemScheme() === 'dark'
}

export function useCodeWideViewport(breakpoint: number, enabled: boolean): boolean {
  return useWindowWidthAtLeast(breakpoint, enabled)
}

import { useSystemScheme } from '../platform/color/scheme.web'
import { useWindowWidthAtLeast } from '../platform/windowSize'

export function useCodeDark(): boolean {
  return useSystemScheme() === 'dark'
}

export function useCodeWideViewport(breakpoint: number, enabled: boolean): boolean {
  return useWindowWidthAtLeast(breakpoint, enabled)
}

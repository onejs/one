import { useSystemScheme } from '../platform/color/scheme.plain.ios'
import { useWindowWidthAtLeast } from '../platform/windowSize.ios'

export function useCodeDark(): boolean {
  return useSystemScheme() === 'dark'
}

export function useCodeWideViewport(breakpoint: number, enabled: boolean): boolean {
  return useWindowWidthAtLeast(breakpoint, enabled)
}

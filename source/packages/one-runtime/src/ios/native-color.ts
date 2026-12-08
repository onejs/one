import type {} from '../native/hostCallContract'

export function nativeCssColor(value: string): number | undefined {
  return __peachCall('normalizeBarColor', value) ?? undefined
}

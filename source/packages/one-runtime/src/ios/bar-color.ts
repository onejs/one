import { systemColorRole } from '../../../one-v3/src/platform/color/systemColor.ios'
import { nativeCssColor } from './native-color'

export type SemanticColor = { semantic: string[] }

export function normalizeBarColor(value: unknown): number | undefined {
  if (typeof value === 'number' && value >>> 0 === value) return value
  if (typeof value === 'string') return nativeCssColor(value)
}

export function processBarColor(
  value: unknown,
): number | SemanticColor | null | undefined {
  const semantic = processBarSystemColor(value)
  if (semantic !== undefined) return semantic
  const rgba = normalizeBarColor(value)
  if (rgba !== undefined) return ((rgba << 24) | (rgba >>> 8)) >>> 0
  return value == null ? value : undefined
}

export function processBarSystemColor(value: unknown): SemanticColor | undefined {
  const role = systemColorRole(value)
  return role === undefined ? undefined : { semantic: [role] }
}

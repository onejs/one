import { styleField } from '../style/schema'
import type { StyleEntry } from '../../web/client'

type ColorEntries = readonly Pick<StyleEntry, 'field' | 'value'>[]

const tintField = styleField('tintColor')
const colorField = styleField('color')
// the computed styles a control takes its colors from
export const controlColors = [tintField, colorField] as const

export function domControlTint(entries: ColorEntries | undefined) {
  return domColor(entries, tintField)
}

export function domTextColor(entries: ColorEntries | undefined) {
  return domColor(entries, colorField)
}

function domColor(entries: ColorEntries | undefined, colorField: number) {
  const color = entries?.find(({ field }) => field === colorField)
  if (!color) return
  const [r, g, b, a] = color.value
  const byte = (value: number) => Math.round(value * 255)
  return ((byte(a) << 24) | (byte(r) << 16) | (byte(g) << 8) | byte(b)) >>> 0
}

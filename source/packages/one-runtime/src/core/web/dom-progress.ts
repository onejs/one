import { readStyleFields } from '../../web/client'
import { controlColors, domControlTint } from './dom-color'
import type { PeachInstance } from '../../web/react-client'

export type DOMProgressSpec = {
  id: string
  label: string
  hint?: string
  tint?: number
  value: number
  valueText?: string
  max: number
  indeterminate: boolean
}

const PROGRESS_STYLES = new Set<number>(controlColors)

export function domProgress(instance: PeachInstance): DOMProgressSpec {
  const props = instance.dom?.props
  const rawMax = Number(props?.max)
  const max = rawMax > 0 && Number.isFinite(rawMax) ? rawMax : 1
  const rawValue = Number(props?.value)
  const computed = instance.container.core.computedStyle?.(instance.node)
  return {
    id: props?.id ?? '',
    label: props?.['aria-label'] ?? '',
    hint: props?.['aria-description'],
    tint: domControlTint(
      computed ? readStyleFields(computed, PROGRESS_STYLES) : undefined,
    ),
    value: Number.isFinite(rawValue) ? Math.max(0, Math.min(rawValue, max)) : 0,
    valueText: props?.['aria-valuetext'],
    max,
    indeterminate: props?.value == null,
  }
}

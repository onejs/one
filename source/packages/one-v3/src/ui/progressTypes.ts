import { stateAttributes, type PartProps } from './parts'
import type { ReactNode } from 'react'

export type ProgressStatus = 'indeterminate' | 'progressing' | 'complete'

export type ProgressState = {
  status: ProgressStatus
  value: number | null
  min: number
  max: number
}

// the props both halves take; a null value is progress of unknown length
type ProgressOwnProps = {
  value: number | null
  min?: number
  max?: number
  // defaults to the share of the range as a percent
  format?: Intl.NumberFormatOptions
  locale?: Intl.LocalesArgument
}

export type ProgressRootProps = Omit<
  PartProps<ProgressState>,
  keyof ProgressOwnProps | 'children'
> &
  ProgressOwnProps & { children?: ReactNode }

export function progressAttributes(state: ProgressState) {
  return stateAttributes({
    indeterminate: state.status === 'indeterminate',
    progressing: state.status === 'progressing',
    complete: state.status === 'complete',
  })
}

export function progressState(value: number | null, min: number, max: number) {
  const status: ProgressStatus =
    value === null ? 'indeterminate' : value >= max ? 'complete' : 'progressing'
  return { status, value, min, max }
}

export function progressShare(value: number, min: number, max: number) {
  if (max <= min) return value >= max ? 1 : 0
  return Math.min(Math.max((value - min) / (max - min), 0), 1)
}

// the value as the Value part and assistive tech read it
export function formatProgress(
  value: number | null,
  { min = 0, max = 100, format, locale }: Omit<ProgressOwnProps, 'value'>,
) {
  if (value === null) return ''
  if (format) return new Intl.NumberFormat(locale, format).format(value)
  return new Intl.NumberFormat(locale, { style: 'percent' }).format(
    progressShare(value, min, max),
  )
}

import type { ChangeDetails } from './primitives/changeDetails'

export type SliderValueChangeReason = 'drag' | 'track-press' | 'keyboard' | 'form-reset'
export type SliderValueChangeDetails = ChangeDetails<SliderValueChangeReason>

// one number for one thumb, an array for a range
export type SliderValue = number | readonly number[]

export type SliderState = {
  values: readonly number[]
  min: number
  max: number
  orientation: 'horizontal' | 'vertical'
  disabled: boolean
  dragging: boolean
}

export type SliderOwnProps<Value extends SliderValue = number> = {
  value?: Value
  defaultValue?: Value
  onValueChange?: (value: Value, details: SliderValueChangeDetails) => void
  // the value once a drag, press or key ends
  onValueCommitted?: (value: Value, details: SliderValueChangeDetails) => void
  min?: number
  max?: number
  step?: number
  // Page keys and Shift with an arrow
  largeStep?: number
  // the least distance between range thumbs, in steps
  minStepsBetweenValues?: number
  orientation?: 'horizontal' | 'vertical'
  disabled?: boolean
  name?: string
  form?: string
  // formats the Value part and each thumb's spoken value
  format?: Intl.NumberFormatOptions
  locale?: Intl.LocalesArgument
}

export function toValues(value: SliderValue | undefined): readonly number[] | undefined {
  if (value === undefined) return undefined
  return typeof value === 'number' ? [value] : value
}

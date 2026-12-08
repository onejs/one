import { useState, type ReactElement } from 'react'
import {
  formatDateValue as format,
  type DateFieldProps,
  type DateFieldType,
} from './dateFieldTypes'
import { useTextControl } from './Input'

// web: the browser's own date, time or datetime-local input, through the same
// text control as Input, so its picker, segments, validation and form are the
// browser's. the value is a Date in local time.

export type { DateFieldProps, DateFieldType } from './dateFieldTypes'
export type { InputState as DateFieldState } from './inputTypes'

// the input's value in local time; what the type leaves out comes from `base`
function parse(text: string, type: DateFieldType, base: Date | null) {
  if (!text) return null
  const [day, time] = type === 'time' ? ['', text] : text.split('T')
  const next = new Date(base ?? Date.now())
  if (day) {
    const [year = 0, month = 1, date = 1] = day.split('-').map(Number)
    next.setFullYear(year, month - 1, date)
  }
  if (time) {
    const [hours = 0, minutes = 0, seconds = 0] = time.split(':').map(Number)
    next.setHours(hours, minutes, seconds, 0)
  }
  return Number.isNaN(next.getTime()) ? null : next
}

export function DateField({
  type = 'date',
  value,
  defaultValue = null,
  onValueChange,
  min,
  max,
  ...props
}: DateFieldProps): ReactElement {
  const [inner, setInner] = useState(defaultValue)
  const current = value === undefined ? inner : value
  return useTextControl('input', {
    ...props,
    type,
    min: format(min, type) || undefined,
    max: format(max, type) || undefined,
    value: format(current, type),
    defaultValue: format(defaultValue, type),
    onValueChange: (text, details) => {
      const next = parse(text, type, current)
      onValueChange?.(next, details)
      if (!details.canceled) setInner(next)
    },
  })
}

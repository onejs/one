import type {
  ControlProps,
  InputValueChangeDetails,
  TextControlOwnProps,
} from './inputTypes'

export type DateFieldType = 'date' | 'time' | 'datetime-local'

// the props both halves take; a date keeps the time of the value it replaces
// and a time keeps its date; on iOS `name` and `required` reach only a Field
type DateFieldOwnProps = {
  type?: DateFieldType
  value?: Date | null
  defaultValue?: Date | null
  onValueChange?: (value: Date | null, details: InputValueChangeDetails) => void
  min?: Date
  max?: Date
  disabled?: boolean
  readOnly?: boolean
  required?: boolean
  name?: string
  form?: string
}

const pad = (part: number) => String(part).padStart(2, '0')

// the value a date input holds, which a form submits
// the text entry hints have no meaning on a date, time or datetime input
export type DateFieldProps = Omit<
  ControlProps<DateFieldOwnProps>,
  Exclude<keyof TextControlOwnProps, keyof DateFieldOwnProps>
> &
  DateFieldOwnProps

export function formatDateValue(date: Date | null | undefined, type: DateFieldType) {
  if (!date) return ''
  const day = `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())}`
  const time = `${pad(date.getHours())}:${pad(date.getMinutes())}`
  if (type === 'date') return day
  if (type === 'time') return time
  return `${day}T${time}`
}

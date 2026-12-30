import { NativeSystemDatePicker } from '@one/runtime/ios/native-swift-ui'
import { use, useState, type ReactElement } from 'react'
import { InsideContainer } from '../platform/containerChildren.native'
import { useControlled } from '../platform/controlled'
import { DatePicker } from '../platform/generated/Controls.native'
import {
  formatDateValue,
  type DateFieldProps,
  type DateFieldType,
} from './dateFieldTypes'
import { FieldContext, useFieldControl } from './fieldContext'
import { renderPart, stateAttributes } from './parts'
import { changeDetails } from './primitives/changeDetails'

export type { DateFieldProps, DateFieldType } from './dateFieldTypes'
export type { InputState as DateFieldState } from './inputTypes'

const COMPONENTS: Record<DateFieldType, 'date' | 'hourAndMinute' | 'dateAndTime'> = {
  date: 'date',
  time: 'hourAndMinute',
  'datetime-local': 'dateAndTime',
}

const EARLIEST = new Date(-8.64e15)
const LATEST = new Date(8.64e15)
const DEFAULT_MINIMUM = new Date(-62_135_769_600_000)
const DEFAULT_MAXIMUM = new Date(64_092_211_200_000)

type DateChange = { value: number; eventCount: number; revision: number }

export function DateField({
  type = 'date',
  value,
  defaultValue = null,
  onValueChange,
  min,
  max,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name,
  form: _form,
  ...props
}: DateFieldProps): ReactElement {
  const [inner, setInner] = useState(defaultValue)
  const [now] = useState(() => new Date())
  const current = value === undefined ? inner : value
  const field = use(FieldContext)
  const composed = use(InsideContainer)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  // the system picker takes no focus, so a press on the Label does nothing
  useFieldControl(field, {
    id: undefined,
    name,
    value: formatDateValue(current, type),
    required,
    disabled: disabledProp,
    labelable: true,
    input: () => null,
    focus: () => false,
  })
  const change = (next: Date) => {
    if (readOnly || next.getTime() === current?.getTime()) return
    const details = changeDetails<'input'>('input')
    onValueChange?.(next, details)
    if (details.canceled) return
    setInner(next)
    field?.onChange(formatDateValue(next, type))
  }
  const controlled = useControlled<DateChange>((event) => change(new Date(event.value)))
  const lowerBound = min ?? (max ? EARLIEST : DEFAULT_MINIMUM)
  const upperBound = max ?? (min ? LATEST : DEFAULT_MAXIMUM)
  const minimumTime = lowerBound instanceof Date ? lowerBound.getTime() : NaN
  const maximumTime = upperBound instanceof Date ? upperBound.getTime() : NaN
  if (![minimumTime, maximumTime].every(Number.isFinite))
    throw new Error('DatePicker selection and in bounds must be valid Date values')
  if (minimumTime > maximumTime)
    throw new Error('DatePicker in lower bound must not be after the upper bound')
  const selection =
    current ?? new Date(Math.min(maximumTime, Math.max(minimumTime, now.getTime())))
  const selectionTime = selection instanceof Date ? selection.getTime() : NaN
  if (!Number.isFinite(selectionTime))
    throw new Error('DatePicker selection and in bounds must be valid Date values')
  if (selectionTime < minimumTime || selectionTime > maximumTime)
    throw new Error('DatePicker selection must be within its in bounds')
  const label = props['aria-label'] ?? field?.labelText ?? ''
  const hint = field?.messageText
  if (composed && !props.render) {
    const testID = props['data-testid']
    return (
      <DatePicker
        selection={selection}
        onSelectionChange={change}
        in={[lowerBound, upperBound]}
        displayedComponents={COMPONENTS[type]}
        label={label}
        swiftStyle={{
          disabled,
          labelsHidden: true,
          accessibilityLabelWithText: label || undefined,
          accessibilityHintWithText: hint,
        }}
        testID={testID === undefined ? undefined : String(testID)}
      />
    )
  }
  const filled = current !== null
  const state = { disabled, readOnly, required, focused: false, filled }
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({ disabled, readonly: readOnly, required, filled }),
      children: (
        <NativeSystemDatePicker
          value={selectionTime}
          minimum={minimumTime}
          maximum={maximumTime}
          components={COMPONENTS[type]}
          label={label}
          hint={hint ?? ''}
          disabled={disabled}
          acknowledgedEvent={controlled.acknowledgedEvent}
          revision={controlled.revision}
          onSystemDateChange={({ nativeEvent }: { nativeEvent: DateChange }) =>
            controlled.onNativeChange(nativeEvent)
          }
        />
      ),
    },
    props,
  )
}

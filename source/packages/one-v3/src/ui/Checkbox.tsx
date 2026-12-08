import { createContext, use, useMemo, type ReactElement } from 'react'
import { useCheckable } from './checkable'
import { renderPart, stateAttributes, type PartProps } from './parts'
import type {
  CheckboxIndicatorOwnProps,
  CheckboxOwnProps,
  CheckboxState,
} from './checkboxTypes'

// a button with the checkbox role, as Base UI and Tamagui draw it, so the
// Indicator is a styleable part; a hidden checkbox carries it into forms, with
// its `indeterminate` kept in step. a wrapping `label`, or one pointing at the
// Root's id, labels and toggles it.

export type {
  CheckboxCheckedChangeDetails,
  CheckboxCheckedChangeReason,
  CheckboxState,
} from './checkboxTypes'

export type CheckboxRootProps = Omit<
  PartProps<CheckboxState>,
  keyof CheckboxOwnProps | 'onChange'
> &
  CheckboxOwnProps
export type CheckboxIndicatorProps = PartProps<CheckboxState> & CheckboxIndicatorOwnProps

const CheckboxContext = createContext<{
  state: CheckboxState
  attributes: Record<`data-${string}`, string>
} | null>(null)

export function Root({
  checked,
  defaultChecked = false,
  onCheckedChange,
  indeterminate = false,
  disabled = false,
  readOnly = false,
  required = false,
  name,
  value,
  uncheckedValue,
  form,
  children,
  ...props
}: CheckboxRootProps): ReactElement {
  const checkable = useCheckable('checkbox', {
    id: props.id,
    checked,
    defaultChecked,
    indeterminate,
    onCheckedChange,
    disabled,
    readOnly,
    required,
    name,
    value,
    uncheckedValue,
    form,
  })
  const { checked: isChecked, disabled: isDisabled } = checkable
  const context = useMemo(
    () => ({
      state: {
        checked: isChecked,
        indeterminate,
        disabled: isDisabled,
        readOnly,
        required,
      },
      attributes: stateAttributes({
        checked: isChecked && !indeterminate,
        unchecked: !isChecked && !indeterminate,
        indeterminate,
        disabled: isDisabled,
        readonly: readOnly,
        required,
      }),
    }),
    [isChecked, indeterminate, isDisabled, readOnly, required],
  )
  return (
    <CheckboxContext value={context}>
      {renderPart(
        'button',
        context.state,
        { ...checkable.own, children },
        props,
        'checkbox',
      )}
      {checkable.inputs}
    </CheckboxContext>
  )
}

// shown while checked or indeterminate
export function Indicator({
  keepMounted = false,
  ...props
}: CheckboxIndicatorProps): ReactElement | null {
  const context = use(CheckboxContext)
  if (!context) throw new Error('Checkbox.Indicator must be inside Checkbox.Root')
  const { state, attributes } = context
  if (!state.checked && !state.indeterminate && !keepMounted) return null
  return renderPart(
    'span',
    state,
    { ...attributes, 'aria-hidden': true },
    props,
    'checkbox.indicator',
  )
}

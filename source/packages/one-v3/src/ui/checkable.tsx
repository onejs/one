import { use, useLayoutEffect, useRef, useState, type ReactElement } from 'react'
import { FieldContext, fieldControlProps, useFieldControl } from './fieldContext'
import { stateAttributes, type ElementProps } from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import { useFormReset, VISUALLY_HIDDEN } from './primitives/formInput'

// the web core Switch and Checkbox share: a button carrying the checked state
// for its role, and a hidden checkbox carrying it into forms. a wrapping
// `label`, or one pointing at the button's id, labels and toggles it.

type CheckableReason = 'press' | 'form-reset'

type CheckableProps = {
  id: string | undefined
  checked: boolean | undefined
  defaultChecked: boolean
  // a checkbox's third state; a press checks it
  indeterminate: boolean
  onCheckedChange:
    | ((checked: boolean, details: ChangeDetails<CheckableReason>) => void)
    | undefined
  disabled: boolean
  readOnly: boolean
  required: boolean
  name: string | undefined
  value: string | undefined
  uncheckedValue: string | undefined
  form: string | undefined
}

export function useCheckable(role: 'switch' | 'checkbox', props: CheckableProps) {
  const field = use(FieldContext)
  const disabled = props.disabled || (field?.state.disabled ?? false)
  const name = props.name ?? field?.state.name
  const [inner, setInner] = useState(props.defaultChecked)
  const checked = props.checked ?? inner
  const { indeterminate, readOnly, required, defaultChecked } = props
  const input = useRef<HTMLInputElement>(null)
  const button = useRef<HTMLButtonElement>(null)
  const needsFormInput =
    name !== undefined || props.form !== undefined || field !== null || required

  const change = (next: boolean, reason: CheckableReason, event?: Event) => {
    const details = changeDetails(reason, event)
    props.onCheckedChange?.(next, details)
    if (details.canceled) return
    setInner(next)
    field?.onChange(next)
  }
  useFieldControl(field, {
    id: props.id,
    name: props.name,
    value: checked,
    required,
    disabled: props.disabled,
    labelable: true,
    input: () => input.current,
    focus: () => {
      button.current?.focus()
      return button.current !== null
    },
  })
  // the hidden input names the form a `form` attribute points at; the button
  // finds an enclosing one
  useFormReset(needsFormInput ? input : button, () => {
    if (checked !== defaultChecked) change(defaultChecked, 'form-reset')
  })
  useLayoutEffect(() => {
    if (input.current) input.current.indeterminate = indeterminate
  }, [indeterminate])

  const attributes = stateAttributes({
    checked: checked && !indeterminate,
    unchecked: !checked && !indeterminate,
    indeterminate,
    disabled,
    readonly: readOnly,
    required,
  })
  const own: ElementProps = {
    ...attributes,
    ...fieldControlProps(field, props.id),
    ref: button,
    type: 'button',
    role,
    'aria-checked': indeterminate ? 'mixed' : checked,
    'aria-readonly': readOnly || undefined,
    'aria-required': required || undefined,
    disabled,
    onClick: (event) => {
      if (readOnly) return
      change(indeterminate || !checked, 'press', event.nativeEvent)
    },
    // a checkbox toggles on Space alone, as the platform's does; Enter submits
    // or does nothing, never the button's click
    onKeyDown:
      role === 'checkbox'
        ? (event) => {
            if (event.key === 'Enter') event.preventDefault()
          }
        : undefined,
    onFocus: () => field?.onFocus(),
    onBlur: () => field?.onBlur(),
  }
  const inputs: ReactElement | null = needsFormInput ? (
    <>
      <input
        ref={input}
        type="checkbox"
        aria-hidden
        tabIndex={-1}
        name={name}
        value={props.value}
        form={props.form}
        checked={checked}
        required={required}
        disabled={disabled}
        style={VISUALLY_HIDDEN}
        // validation focuses the input; the button takes it
        onFocus={() => button.current?.focus()}
        onChange={() => undefined}
      />
      {name !== undefined && props.uncheckedValue !== undefined && !checked && (
        <input
          type="hidden"
          name={name}
          value={props.uncheckedValue}
          form={props.form}
          disabled={disabled}
        />
      )}
    </>
  ) : null
  return {
    checked,
    disabled,
    own,
    inputs,
    label: field?.labelText,
    press: () => button.current?.click(),
  }
}

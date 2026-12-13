import { use, useCallback, useMemo, useRef, useState, type ReactElement } from 'react'
import { handlePaste } from './paste'
import { FieldContext, fieldControlProps, useFieldControl } from './fieldContext'
import { RenderPart, stateAttributes, useMergedRefs } from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useFormReset } from './primitives/formInput'
import type {
  ControlProps,
  InputProps,
  InputState,
  InputValueChangeReason,
  TextAreaProps,
  TextControlOwnProps,
} from './inputTypes'

// web: Base UI's Input, the platform's own `input` or `textarea`, so typing,
// selection, autofill, validation and the form are the browser's. the value is
// always React's, which is what lets a parent refuse a change.

export type {
  ControlProps,
  InputProps,
  InputState,
  TextAreaProps,
  InputValueChangeDetails,
  InputValueChangeReason,
} from './inputTypes'

// the shared text control, also the web half of DateField
export function useTextControl(
  tag: 'input' | 'textarea',
  {
    value,
    defaultValue = '',
    onValueChange,
    disabled: disabledProp = false,
    readOnly = false,
    required = false,
    name: nameProp,
    ref: callerRef,
    ...props
  }: ControlProps<TextControlOwnProps>,
) {
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const name = nameProp ?? field?.state.name
  const [inner, setInner] = useState(defaultValue)
  const current = value ?? inner
  const [focused, setFocused] = useState(false)
  const element = useRef<HTMLInputElement | HTMLTextAreaElement>(null)
  // react focuses an `autoFocus` field as it mounts, which one inside a dialog
  // not yet shown cannot take. the attribute is how the dialog finds the field
  // that asked for focus when it opens
  const asksFocus = props.autoFocus === true
  const inputRef = useCallback(
    (node: HTMLElement | null) => {
      element.current =
        node instanceof HTMLInputElement || node instanceof HTMLTextAreaElement
          ? node
          : null
      node?.toggleAttribute('autofocus', asksFocus)
    },
    [asksFocus],
  )
  const ref = useMergedRefs(inputRef, callerRef)
  const state = useMemo<InputState>(
    () => ({ disabled, readOnly, required, focused, filled: current !== '' }),
    [disabled, readOnly, required, focused, current],
  )
  const change = (next: string, reason: InputValueChangeReason, event?: Event) => {
    if (next === current) return
    const details = changeDetails(reason, event)
    onValueChange?.(next, details)
    if (details.canceled) return
    setInner(next)
    field?.onChange(next)
  }
  useFieldControl(field, {
    id: props.id,
    name: nameProp,
    value: current,
    required,
    disabled: disabledProp,
    labelable: true,
    input: () => element.current,
    focus: () => {
      const node = element.current
      if (!node) return false
      node.focus()
      node.select()
      return true
    },
  })
  useFormReset(element, () => change(defaultValue, 'form-reset'))
  return (
    <RenderPart
      name={tag}
      tag={tag}
      state={state}
      own={{
        ...stateAttributes({
          disabled,
          readonly: readOnly,
          required,
          focused,
          filled: state.filled,
        }),
        ...fieldControlProps(field, props.id),
        ref,
        value: current,
        name,
        disabled,
        readOnly,
        required,
        onChange: (event) => {
          const target = event.currentTarget
          if (target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement)
            change(target.value, 'input', event.nativeEvent)
        },
        onFocus: () => {
          setFocused(true)
          field?.onFocus()
        },
        onBlur: () => {
          setFocused(false)
          field?.onBlur()
        },
      }}
      props={props}
    />
  )
}

export function Input(props: InputProps): ReactElement {
  return useTextControl('input', props)
}

export function TextArea(props: TextAreaProps): ReactElement {
  const { onPasteItems, ...rest } = props
  const original = rest.onPaste
  return useTextControl(
    'textarea',
    onPasteItems
      ? {
          ...rest,
          onPaste(event) {
            original?.(event)
            handlePaste(event, onPasteItems)
          },
        }
      : rest,
  )
}

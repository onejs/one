import {
  use,
  useLayoutEffect,
  useRef,
  useState,
  type ComponentProps,
  type ReactElement,
} from 'react'
import {
  SecureField as IOSSecureField,
  TextField as IOSTextField,
} from '../platform/generated/Controls.native'
import { htmlTextInputTraits } from '../platform/htmlTextInput'
import { FieldContext, FormContext, useFieldControl } from './fieldContext'
import * as Parts from './Input.tsx'
import { renderPart, stateAttributes, useMergedRefs } from './parts'
import { changeDetails } from './primitives/changeDetails'
import type { ControlProps, InputOwnProps, InputProps, TextAreaProps } from './inputTypes'

// ios: One's SwiftUI TextField, a SecureField for a password, and for a
// TextArea the TextField that grows along the vertical axis. the HTML
// attributes pick the keyboard, capitalization, correction, autofill and
// return key as WebKit does when it focuses the same field. the part is an
// element around the field, so styles and state attributes land on it, and
// focusing or blurring it from code focuses or blurs the field.

export type {
  ControlProps,
  InputProps,
  InputState,
  TextAreaProps,
  InputValueChangeDetails,
  InputValueChangeReason,
} from './inputTypes'

type SwiftStyle = NonNullable<ComponentProps<typeof IOSTextField>['swiftStyle']>

const SINGLE_LINE = {
  display: 'flex',
  flexDirection: 'column',
  justifyContent: 'center',
} as const

function TextControl({
  type = 'text',
  multiline,
  value,
  defaultValue = '',
  onValueChange,
  placeholder,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name,
  maxLength,
  inputMode,
  enterKeyHint,
  autoComplete,
  autoCapitalize,
  autoCorrect,
  autoFocus = false,
  form: _form,
  ref: callerRef,
  ...props
}: ControlProps<InputOwnProps> & { multiline?: boolean }): ReactElement {
  const element = useRef<HTMLElement | null>(null)
  const ref = useMergedRefs<HTMLElement>(element, callerRef)
  const owner = use(FieldContext)
  const form = use(FormContext)
  const disabled = disabledProp || (owner?.state.disabled ?? false)
  const [inner, setInner] = useState(defaultValue)
  const current = value ?? inner
  const [focused, setFocused] = useState(autoFocus)
  // the native field does not report a focus it was asked for, so the element takes it
  // here, and has it to lose, with onBlur, when editing ends
  const takeFocus = () => {
    setFocused(true)
    element.current?.focus()
  }
  useLayoutEffect(() => {
    if (autoFocus) takeFocus()
  }, [])
  useFieldControl(owner, {
    id: undefined,
    name,
    value: current,
    required,
    disabled: disabledProp,
    labelable: true,
    input: () => null,
    focus: () => {
      takeFocus()
      return true
    },
  })
  // a new revision makes the field take its text from React again, so an
  // edit that is refused or cut to maxLength leaves the field as React has it
  const [revision, setRevision] = useState(0)
  const refuse = () => setRevision((count) => count + 1)
  // a value React changed without an edit, such as a clear button, is sent too
  const [shown, setShown] = useState(current)
  if (shown !== current) {
    setShown(current)
    setRevision((count) => count + 1)
  }
  const change = (typed: string) => {
    const next = maxLength === undefined ? typed : typed.slice(0, maxLength)
    if (readOnly || next === current) {
      if (typed !== current) refuse()
      return
    }
    const details = changeDetails<'input'>('input')
    onValueChange?.(next, details)
    if (details.canceled) {
      refuse()
      return
    }
    setInner(next)
    setShown(next)
    owner?.onChange(next)
    if (next !== typed) refuse()
  }
  const swiftStyle: SwiftStyle = {
    disabled: disabled || undefined,
    ...htmlTextInputTraits(type, {
      inputMode,
      enterKeyHint,
      autoComplete,
      autoCapitalize,
      autoCorrect,
    }),
    accessibilityHintWithText: owner?.messageText,
  }
  const field = {
    text: current,
    onTextChange: change,
    revision,
    label: props['aria-label'] ?? owner?.labelText ?? '',
    focused,
    onFocusChange: (next: boolean) => {
      setFocused(next)
      if (next) {
        element.current?.focus()
        owner?.onFocus()
      } else {
        element.current?.blur()
        owner?.onBlur()
      }
    },
    prompt: placeholder ?? '',
    // Return in a single-line field submits its form, as the browser's implicit submission does
    onSubmit: multiline ? undefined : () => form?.submit({ event: undefined }),
    swiftStyle,
  }
  const filled = current !== ''
  return renderPart(
    'div',
    { disabled, readOnly, required, focused, filled },
    {
      ...stateAttributes({ disabled, readonly: readOnly, required, focused, filled }),
      ref,
      // a single line sits in the middle of its box, as an <input> draws it
      style: multiline ? undefined : SINGLE_LINE,
      tabIndex: disabled ? undefined : -1,
      onFocus: () => setFocused(true),
      onBlur: () => setFocused(false),
      children:
        type === 'password' ? (
          <IOSSecureField {...field} />
        ) : (
          <IOSTextField {...field} axis={multiline ? 'vertical' : 'horizontal'} />
        ),
    },
    props,
    multiline ? 'textarea' : 'input',
  )
}

export function Input(props: InputProps): ReactElement {
  if (props.render) return <Parts.Input {...props} />
  return <TextControl {...props} />
}

// the native field grows with its text instead of holding rows
export function TextArea(props: TextAreaProps): ReactElement {
  if (props.render) return <Parts.TextArea {...props} />
  const { rows: _rows, type: _type, ...field } = props
  return <TextControl {...field} multiline />
}

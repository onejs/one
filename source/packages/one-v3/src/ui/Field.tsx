import { use, useId, useLayoutEffect, type ReactElement, type ReactNode } from 'react'
import { useComposedFieldPart } from './fieldComposition'
import { FieldContext, useFieldPart, useFieldRoot } from './fieldContext'
import { FieldsetContext } from './fieldsetContext'
import { renderPart, stateAttributes, textOf, type PartProps } from './parts'
import type { FieldErrorOwnProps, FieldOwnProps, FieldState } from './fieldTypes'

// Base UI's Field parts on Tamagui's field core. the Label is a `label`
// for the control, the Description and a shown Error describe it, and the
// control inside registers with the Field, which validates it by the browser's
// flags and the app's validator. the parts also hand the Field their text, which
// a native control reads as its accessibility label and hint.

export type {
  FieldState,
  FieldValidator,
  FieldValidityData,
  FieldValidityState,
} from './fieldTypes'

export type FieldRootProps = Omit<PartProps<FieldState>, keyof FieldOwnProps> &
  FieldOwnProps
export type FieldErrorProps = PartProps<FieldState> & FieldErrorOwnProps

function stateData(state: FieldState) {
  return stateAttributes({
    valid: state.valid === true,
    invalid: state.valid === false,
    touched: state.touched,
    dirty: state.dirty,
    filled: state.filled,
    focused: state.focused,
    disabled: state.disabled,
  })
}

export function Root({
  name,
  disabled,
  invalid,
  validate,
  validationMode,
  validationDebounceTime,
  ...props
}: FieldRootProps): ReactElement {
  const fieldset = use(FieldsetContext)
  const ComposedPart = useComposedFieldPart()
  const field = useFieldRoot({
    name,
    disabled: disabled || fieldset?.disabled,
    invalid,
    validate,
    validationMode,
    validationDebounceTime,
  })
  return (
    <FieldContext value={field}>
      {ComposedPart && !props.render ? (
        <ComposedPart part="root" testID={props['data-testid']}>
          {props.children}
        </ComposedPart>
      ) : (
        renderPart('div', field.state, stateData(field.state), props, 'field')
      )}
    </FieldContext>
  )
}

const WRAPPED_CONTROL =
  'button, input, select, textarea, a[href], [tabindex], [data-one-ui-control]'

export function Label({ id, ...props }: PartProps<FieldState>): ReactElement {
  const field = useFieldPart('Label')
  const ComposedPart = useComposedFieldPart()
  const generated = useId()
  const labelId = id ?? generated
  const text = textOf(props.children).trim() || undefined
  const { registerLabel } = field
  useLayoutEffect(() => registerLabel(labelId, text), [registerLabel, labelId, text])
  if (ComposedPart && !props.render) {
    return (
      <ComposedPart part="label" testID={props['data-testid']}>
        {text}
      </ComposedPart>
    )
  }
  return renderPart(
    'label',
    field.state,
    {
      ...stateData(field.state),
      id: labelId,
      htmlFor: field.labelFor,
      // a double click selects the control's text, never the label's
      onMouseDown: (event) => {
        if (event.detail > 1) event.preventDefault()
      },
      // a press on a control the label wraps, such as a radio of a RadioGroup
      // or a Slider's track, is that control's own
      onClick: (event) => {
        if (field.labelFor) return
        const hit =
          event.target instanceof Element ? event.target.closest(WRAPPED_CONTROL) : null
        if (hit && event.currentTarget.contains(hit)) return
        field.focusControl()
      },
    },
    props,
    'field.label',
  )
}

export function Description({ id, ...props }: PartProps<FieldState>): ReactElement {
  const field = useFieldPart('Description')
  const ComposedPart = useComposedFieldPart()
  const generated = useId()
  const messageId = id ?? generated
  const text = textOf(props.children).trim() || undefined
  const { registerMessage } = field
  useLayoutEffect(
    () => registerMessage(messageId, text),
    [registerMessage, messageId, text],
  )
  if (ComposedPart && !props.render) {
    return (
      <ComposedPart part="description" testID={props['data-testid']}>
        {text}
      </ComposedPart>
    )
  }
  return renderPart(
    'p',
    field.state,
    { ...stateData(field.state), id: messageId },
    props,
    'field.description',
  )
}

export function Error({
  id,
  match,
  children,
  ...props
}: FieldErrorProps): ReactElement | null {
  const field = useFieldPart('Error')
  const ComposedPart = useComposedFieldPart()
  const generated = useId()
  const messageId = id ?? generated
  const { state, validity, registerMessage } = field
  const shown =
    match === true ||
    (!state.disabled &&
      (typeof match === 'string' ? validity.state[match] : state.valid === false))
  const message: ReactNode = children ?? state.errors.join('\n')
  const text = textOf(message).trim() || undefined
  useLayoutEffect(() => {
    if (shown) return registerMessage(messageId, text)
  }, [shown, registerMessage, messageId, text])
  if (!shown) return null
  if (ComposedPart && !props.render) {
    return (
      <ComposedPart part="error" testID={props['data-testid']}>
        {text}
      </ComposedPart>
    )
  }
  return renderPart(
    'div',
    state,
    { ...stateData(state), id: messageId, children: message },
    props,
    'field.error',
  )
}

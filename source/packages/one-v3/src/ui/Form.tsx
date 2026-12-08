import { FormContext, useFormRoot } from './fieldContext'
import { renderPart, type PartProps } from './parts'
import type { FormOwnProps, FormValues } from './fieldTypes'
import type { ReactElement } from 'react'

// a `form` that leaves validation to its Fields (`novalidate`), so the
// browser's bubbles never show. a submit validates every field, focuses the
// first invalid control, and otherwise hands the values by field name to
// `onFormSubmit`. Submit is the form's submit button.

export type {
  FormActions,
  FormErrors,
  FormSubmitDetails,
  FormValidationMode,
  FormValues,
} from './fieldTypes'

type FormState = Record<string, never>
const STATE: FormState = {}

export type FormRootProps<Values extends FormValues = FormValues> = Omit<
  PartProps<FormState>,
  keyof FormOwnProps
> &
  FormOwnProps<Values>

export function Root<Values extends FormValues = FormValues>(
  props: FormRootProps<Values>,
): ReactElement
export function Root({
  validationMode,
  errors,
  onFormSubmit,
  actionsRef,
  ...props
}: FormRootProps): ReactElement {
  const form = useFormRoot({ validationMode, errors, onFormSubmit, actionsRef })
  return (
    <FormContext value={form}>
      {renderPart(
        'form',
        STATE,
        {
          noValidate: true,
          onSubmit: (event) => {
            event.preventDefault()
            form.submit({ event: event.nativeEvent })
          },
        },
        props,
        'form',
      )}
    </FormContext>
  )
}

export function Submit(props: PartProps<FormState>): ReactElement {
  return renderPart('button', STATE, { type: 'submit' }, props, 'form.submit')
}

import type {
  FormValues,
  ValidationMode,
  Validator,
  ValidityFlags,
} from './primitives/validation'
import type { ReactNode } from 'react'

export type ComposedFieldPartProps = {
  part: 'root' | 'label' | 'description' | 'error'
  children?: ReactNode
  testID?: string | number | boolean
}

export type {
  FormValues,
  StandardSchemaV1,
  ValidationMode as FormValidationMode,
  Validator as FieldValidator,
  ValidityData as FieldValidityData,
  ValidityFlags as FieldValidityState,
} from './primitives/validation'

// server errors by field name
export type FormErrors = Record<string, string | string[]>

export type FormSubmitDetails = { event: Event | undefined }

export type FormActions = {
  // validates one field by name, or every field
  validate: (name?: string) => void
}

export type FormOwnProps<Values extends FormValues = FormValues> = {
  validationMode?: ValidationMode
  errors?: FormErrors
  onFormSubmit?: (values: Values, details: FormSubmitDetails) => void
  actionsRef?: { current: FormActions | null }
}

export type FieldState = {
  name: string | undefined
  value: unknown
  error: string
  errors: string[]
  validity: ValidityFlags
  // null until validated
  valid: boolean | null
  touched: boolean
  dirty: boolean
  filled: boolean
  focused: boolean
  disabled: boolean
}

export type FieldOwnProps = {
  name?: string
  disabled?: boolean
  // marks the field invalid whatever its validators say
  invalid?: boolean
  validate?: Validator
  validationMode?: ValidationMode
  // waits this long after the last change before an onChange validation
  validationDebounceTime?: number
}

export type FieldErrorOwnProps = {
  // true always shows; a validity flag shows while it is set
  match?: boolean | Exclude<keyof ValidityFlags, 'valid'>
}

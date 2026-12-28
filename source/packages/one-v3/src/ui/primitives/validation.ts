// field validation as Tamagui's field core runs it: the browser's validity flags
// first, then the app's validator, a function or a Standard Schema, whose async
// result commits only while it is still the latest run.

export type FormValues = Record<string, unknown>
export type ValidationMode = 'onSubmit' | 'onBlur' | 'onChange'
export type ValidationResult = string | string[] | null | void

type StandardSchemaIssue = {
  message: string
  path?: ReadonlyArray<PropertyKey | { key: PropertyKey }>
}

type SchemaResult =
  | { value: unknown; issues?: undefined }
  | { issues: ReadonlyArray<StandardSchemaIssue> }

export type StandardSchemaV1 = {
  readonly '~standard': {
    readonly version: 1
    readonly vendor: string
    readonly validate: (value: unknown) => SchemaResult | Promise<SchemaResult>
  }
}

export type Validator =
  | ((
      value: unknown,
      formValues: FormValues,
    ) => ValidationResult | Promise<ValidationResult>)
  | StandardSchemaV1

export type ValidityFlags = {
  badInput: boolean
  customError: boolean
  patternMismatch: boolean
  rangeOverflow: boolean
  rangeUnderflow: boolean
  stepMismatch: boolean
  tooLong: boolean
  tooShort: boolean
  typeMismatch: boolean
  valueMissing: boolean
  // null until the field is first validated
  valid: boolean | null
}

export type ValidityData = {
  state: ValidityFlags
  error: string
  errors: string[]
  value: unknown
  initialValue: unknown
}

const FLAGS = [
  'badInput',
  'customError',
  'patternMismatch',
  'rangeOverflow',
  'rangeUnderflow',
  'stepMismatch',
  'tooLong',
  'tooShort',
  'typeMismatch',
  'valueMissing',
] as const

export function validityFlags(valid: boolean | null = null): ValidityFlags {
  return {
    badInput: false,
    customError: false,
    patternMismatch: false,
    rangeOverflow: false,
    rangeUnderflow: false,
    stepMismatch: false,
    tooLong: false,
    tooShort: false,
    typeMismatch: false,
    valueMissing: false,
    valid,
  }
}

// an element the browser validates
type ValidatableInput = {
  disabled?: boolean
  validity: Readonly<ValidityFlags & { valid: boolean }>
  validationMessage: string
  setCustomValidity: (message: string) => void
}

export function isValidatable(input: unknown): input is ValidatableInput {
  return (
    typeof input === 'object' &&
    input !== null &&
    'validity' in input &&
    'setCustomValidity' in input &&
    typeof input.setCustomValidity === 'function' &&
    !('disabled' in input && input.disabled === true)
  )
}

// the browser's flags, keeping an untouched empty required field valid until a
// change or a submit asks for it
export function nativeValidity(input: ValidatableInput, showValueMissing: boolean) {
  const state = validityFlags(input.validity.valid)
  for (const key of FLAGS) state[key] = input.validity[key]
  if (showValueMissing || !state.valueMissing) return state
  const other = FLAGS.some((key) => key !== 'valueMissing' && state[key])
  return other ? state : { ...state, valueMissing: false, valid: true }
}

export function isFilled(value: unknown) {
  if (value === null || value === undefined || value === false) return false
  if (typeof value === 'string' || Array.isArray(value)) return value.length > 0
  return true
}

// onSubmit validates on change once a submit has been tried
export function validatesOnChange(mode: ValidationMode, submitAttempted: boolean) {
  return mode === 'onChange' || (mode === 'onSubmit' && submitAttempted)
}

function isPromiseLike<Value>(value: unknown): value is PromiseLike<Value> {
  return (
    (typeof value === 'object' || typeof value === 'function') &&
    value !== null &&
    'then' in value &&
    typeof value.then === 'function'
  )
}

function fromFunction(result: ValidationResult) {
  if (result === null || result === undefined || result === '') return []
  return Array.isArray(result) ? result.filter(Boolean) : [result]
}

function fromSchema(result: SchemaResult) {
  return result.issues ? result.issues.map((issue) => issue.message).filter(Boolean) : []
}

// the validator's messages; none means valid
export function runValidator(
  validator: Validator,
  value: unknown,
  formValues: FormValues,
): string[] | Promise<string[]> {
  if ('~standard' in validator) {
    const result = validator['~standard'].validate(value)
    return isPromiseLike<SchemaResult>(result)
      ? Promise.resolve(result).then(fromSchema)
      : fromSchema(result)
  }
  const result = validator(value, formValues)
  return isPromiseLike<ValidationResult>(result)
    ? Promise.resolve(result).then(fromFunction)
    : fromFunction(result)
}

// commits a result only while it is the latest run, so a slow async validator
// never overwrites a newer value's result
export function validationCommitter<Value>() {
  let latest = 0
  return {
    invalidate() {
      latest += 1
    },
    // settles once an async result is committed or superseded
    run(
      value: Value | PromiseLike<Value>,
      commit: (value: Value) => void,
    ): Promise<void> | undefined {
      latest += 1
      const run = latest
      if (!isPromiseLike<Value>(value)) {
        commit(value)
        return undefined
      }
      return Promise.resolve(value).then((resolved) => {
        if (run === latest) commit(resolved)
      })
    },
  }
}

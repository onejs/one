import {
  createContext,
  use,
  useCallback,
  useEffect,
  useId,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import { stateAttributes } from './parts'
import {
  isFilled,
  isValidatable,
  nativeValidity,
  runValidator,
  validatesOnChange,
  validationCommitter,
  validityFlags,
  type FormValues,
  type ValidationMode,
  type ValidityData,
} from './primitives/validation'
import type {
  FieldOwnProps,
  FieldState,
  FormErrors,
  FormOwnProps,
  FormSubmitDetails,
} from './fieldTypes'

// the state both halves of Field and Form share, ported from Tamagui's field
// core: a Field validates its control by the browser's flags and the app's
// validator, by the form's mode, and a Form validates every field on submit,
// focuses the first invalid control, and takes server errors by field name.

const NO_ERRORS: FormErrors = {}

function hasError(errors: FormErrors, name: string | undefined) {
  if (name === undefined || !(name in errors)) return false
  const error = errors[name]
  return Array.isArray(error) ? error.length > 0 : Boolean(error)
}

type FormField = {
  getName: () => string | undefined
  // `client` leaves out errors the server returned
  getValid: (client: boolean) => boolean | null
  getValue: () => unknown
  // settles once an async validator's result is in
  validate: () => Promise<void> | undefined
  focus: () => boolean
}

type FormContextValue = {
  validationMode: ValidationMode
  errors: FormErrors
  submitAttempted: { current: boolean }
  submit: (details: FormSubmitDetails) => void
  clearErrors: (name: string | undefined) => void
  invalidateSubmit: () => void
  getValues: () => FormValues
  registerField: (field: FormField) => () => void
}

export const FormContext = createContext<FormContextValue | null>(null)

export function useFormRoot({
  validationMode = 'onSubmit',
  errors: external,
  onFormSubmit,
  actionsRef,
}: FormOwnProps): FormContextValue {
  const fields = useRef(new Set<FormField>())
  const submitAttempted = useRef(false)
  const submitRevision = useRef(0)
  const submitted = useRef(false)
  const [errors, setErrors] = useState(external ?? NO_ERRORS)
  const [source, setSource] = useState(external)
  if (source !== external) {
    setSource(external)
    setErrors(external ?? NO_ERRORS)
  }

  const invalidateSubmit = useCallback(() => {
    submitRevision.current += 1
  }, [])
  useLayoutEffect(() => invalidateSubmit, [invalidateSubmit])

  const registerField = useCallback(
    (field: FormField) => {
      invalidateSubmit()
      fields.current.add(field)
      return () => {
        fields.current.delete(field)
        invalidateSubmit()
      }
    },
    [invalidateSubmit],
  )

  const getValues = useCallback(() => {
    const values: FormValues = {}
    for (const field of fields.current) {
      const name = field.getName()
      if (name !== undefined) values[name] = field.getValue()
    }
    return values
  }, [])

  const clearErrors = useCallback((name: string | undefined) => {
    setErrors((current) => {
      if (name === undefined || !hasError(current, name)) return current
      const rest = { ...current }
      delete rest[name]
      return rest
    })
  }, [])

  // true when a field is invalid, focusing the first that takes focus. `client`
  // judges only the fields' own validity, without the server's errors
  const focusFirstInvalid = useCallback((current: FormErrors, client: boolean) => {
    let invalid = false
    for (const field of fields.current) {
      if (!hasError(current, field.getName()) && field.getValid(client) !== false)
        continue
      invalid = true
      if (field.focus()) return true
    }
    return invalid
  }, [])

  // a submit waits for async validators, and errors the server returned for
  // the last submit never stop the next one: the server judges it again
  const submit = useCallback(
    (details: FormSubmitDetails) => {
      const revision = ++submitRevision.current
      submitAttempted.current = true
      const runs = [...fields.current].flatMap((field) => field.validate() ?? [])
      const finish = () => {
        if (revision !== submitRevision.current || focusFirstInvalid(NO_ERRORS, true))
          return
        submitted.current = true
        onFormSubmit?.(getValues(), details)
      }
      if (runs.length) void Promise.all(runs).then(finish)
      else finish()
    },
    [focusFirstInvalid, getValues, onFormSubmit],
  )

  // errors the server returns for a submit focus their field
  useEffect(() => {
    if (!submitted.current) return
    submitted.current = false
    focusFirstInvalid(errors, false)
  }, [errors, focusFirstInvalid])

  useImperativeHandle(
    actionsRef,
    () => ({
      validate(name?: string) {
        for (const field of fields.current) {
          if (name === undefined || field.getName() === name) field.validate()
        }
      },
    }),
    [],
  )

  return useMemo(
    () => ({
      validationMode,
      errors,
      submitAttempted,
      submit,
      clearErrors,
      invalidateSubmit,
      getValues,
      registerField,
    }),
    [
      validationMode,
      errors,
      submit,
      clearErrors,
      invalidateSubmit,
      getValues,
      registerField,
    ],
  )
}

// what a control tells its Field when it mounts or its props change
type FieldControl = {
  id: string | undefined
  name: string | undefined
  value: unknown
  required: boolean
  disabled: boolean
  // a form element a `label` points at; a press on the Label focuses any other
  labelable: boolean
  // the element the browser validates, on web
  input: () => unknown
  // focuses the control, true when it took focus
  focus: () => boolean
}

type Entry = { key: symbol; id: string; text: string | undefined }

type FieldContextValue = {
  state: FieldState
  validity: ValidityData
  controlId: string
  // the Label's `for`, when the control is labelable
  labelFor: string | undefined
  labelId: string | undefined
  labelText: string | undefined
  messageIds: string | undefined
  messageText: string | undefined
  registerLabel: (id: string, text: string | undefined) => () => void
  registerMessage: (id: string, text: string | undefined) => () => void
  registerControl: (control: FieldControl) => () => void
  // a value the control was given rather than one a user changed
  syncValue: (value: unknown) => void
  focusControl: () => void
  onFocus: () => void
  onBlur: () => void
  onChange: (value: unknown) => void
}

export const FieldContext = createContext<FieldContextValue | null>(null)

export function useFieldPart(part: string) {
  const field = use(FieldContext)
  if (!field) throw new Error(`Field.${part} must be inside Field.Root`)
  return field
}

function useEntries() {
  const [entries, setEntries] = useState<Entry[]>([])
  const register = useCallback((id: string, text: string | undefined) => {
    const key = Symbol(id)
    setEntries((current) => [...current, { key, id, text }])
    return () => setEntries((current) => current.filter((entry) => entry.key !== key))
  }, [])
  return [entries, register] as const
}

const EMPTY: string[] = []

// a slider's or a multiple select's values compare by their items
function sameValue(a: unknown, b: unknown) {
  if (Object.is(a, b)) return true
  return (
    Array.isArray(a) &&
    Array.isArray(b) &&
    a.length === b.length &&
    a.every((item, index) => Object.is(item, b[index]))
  )
}

export function useFieldRoot({
  name: nameProp,
  disabled: disabledProp = false,
  invalid = false,
  validate,
  validationMode,
  validationDebounceTime = 0,
}: FieldOwnProps): FieldContextValue {
  const form = use(FormContext)
  const base = useId()
  const [labels, registerLabel] = useEntries()
  const [messages, registerMessage] = useEntries()
  const [control, setControl] = useState<FieldControl>()
  const controlRef = useRef<FieldControl>(undefined)
  const initial = useRef<{ value: unknown }>(undefined)
  const valueRef = useRef<unknown>(undefined)
  const dirtyRef = useRef(false)
  const validRef = useRef<boolean | null>(null)
  const debounce = useRef<ReturnType<typeof setTimeout>>(undefined)
  const [value, setValue] = useState<unknown>()
  const [touched, setTouched] = useState(false)
  const [dirty, setDirty] = useState(false)
  const [focused, setFocused] = useState(false)
  const [validity, setValidity] = useState<ValidityData>(() => ({
    state: validityFlags(),
    error: '',
    errors: [],
    value: undefined,
    initialValue: undefined,
  }))

  const name = nameProp ?? control?.name
  const disabled = disabledProp || (control?.disabled ?? false)
  const mode = validationMode ?? form?.validationMode ?? 'onSubmit'
  const external = name === undefined ? undefined : form?.errors[name]
  const externalErrors = useMemo(
    () =>
      external === undefined ? EMPTY : Array.isArray(external) ? external : [external],
    [external],
  )
  const externallyInvalid = invalid || externalErrors.some(Boolean)
  const valid = externallyInvalid ? false : disabled ? null : validity.state.valid
  const errors = externalErrors.length ? externalErrors : validity.errors

  // the latest render's values, for callbacks that outlive it
  const latest = useRef({
    name,
    disabled,
    invalid,
    externallyInvalid,
    mode,
    form,
    validate,
  })
  useLayoutEffect(() => {
    latest.current = { name, disabled, invalid, externallyInvalid, mode, form, validate }
  })
  const currentValid = useCallback((client = false) => {
    const now = latest.current
    const forced = client ? now.invalid : now.externallyInvalid
    return now.disabled ? null : forced ? false : validRef.current
  }, [])

  const [committer] = useState(validationCommitter<ValidityData>)
  const publish = useCallback((data: ValidityData) => {
    const input = controlRef.current?.input()
    if (isValidatable(input)) {
      input.setCustomValidity(data.state.customError ? data.errors.join('\n') : '')
    }
    validRef.current = data.state.valid
    setValue(data.value)
    setValidity(data)
  }, [])

  const validateValue = useCallback(
    (next: unknown, submit: boolean, fromChange: boolean) => {
      clearTimeout(debounce.current)
      const { form, validate } = latest.current
      const showValueMissing =
        dirtyRef.current || submit || (form?.submitAttempted.current ?? false)
      const current = controlRef.current
      const input = current?.input()
      if (fromChange && isValidatable(input)) input.setCustomValidity('')
      let state = validityFlags(true)
      let message = ''
      if (isValidatable(input)) {
        state = nativeValidity(input, showValueMissing)
        message = state.valid === false ? input.validationMessage : ''
      } else if (current?.required && !isFilled(next) && showValueMissing) {
        // Chromium's messages for an unchecked required box and an empty field
        state = { ...validityFlags(false), valueMissing: true }
        message =
          typeof next === 'boolean'
            ? 'Please check this box if you want to proceed.'
            : 'Please fill out this field.'
      }
      const initialValue = initial.current?.value
      const result = (custom: string[]): ValidityData => {
        if (custom.length) {
          return {
            state: { ...state, valid: false, customError: true },
            error: custom[0] ?? '',
            errors: custom,
            value: next,
            initialValue,
          }
        }
        if (state.valid === false) {
          return {
            state,
            error: message,
            errors: message ? [message] : [],
            value: next,
            initialValue,
          }
        }
        return {
          state: validityFlags(true),
          error: '',
          errors: [],
          value: next,
          initialValue,
        }
      }
      if (message && !fromChange) return committer.run(result([]), publish)
      const custom = validate ? runValidator(validate, next, form?.getValues() ?? {}) : []
      return committer.run(
        custom instanceof Promise ? custom.then(result) : result(custom),
        publish,
      )
    },
    [committer, publish],
  )

  const registerControl = useCallback((next: FieldControl) => {
    controlRef.current = next
    setControl(next)
    if (!initial.current) {
      initial.current = { value: next.value }
      valueRef.current = next.value
      setValue(next.value)
      setValidity((current) => ({ ...current, initialValue: next.value }))
    }
    return () => {
      if (controlRef.current !== next) return
      controlRef.current = undefined
      setControl(undefined)
    }
  }, [])

  const onFocus = useCallback(() => setFocused(true), [])

  const onBlur = useCallback(() => {
    setTouched(true)
    setFocused(false)
    if (latest.current.mode === 'onBlur') validateValue(valueRef.current, false, false)
  }, [validateValue])

  // a change validates once the control has rendered it, since the browser
  // validates the element the control renders
  const pending = useRef<{ value: unknown; fromChange: boolean }>(undefined)
  const [changes, setChanges] = useState(0)
  useLayoutEffect(() => {
    const change = pending.current
    if (!change) return
    pending.current = undefined
    validateValue(change.value, false, change.fromChange)
  }, [changes, validateValue])
  const validateRendered = useCallback((next: unknown, fromChange: boolean) => {
    pending.current = { value: next, fromChange }
    setChanges((count) => count + 1)
  }, [])

  const onChange = useCallback(
    (next: unknown) => {
      valueRef.current = next
      setValue(next)
      committer.invalidate()
      clearTimeout(debounce.current)
      const nextDirty = !Object.is(next, initial.current?.value)
      dirtyRef.current = nextDirty
      setDirty(nextDirty)
      const { form, mode, name } = latest.current
      form?.invalidateSubmit()
      form?.clearErrors(name)
      if (validatesOnChange(mode, form?.submitAttempted.current ?? false)) {
        if (mode === 'onChange' && validationDebounceTime > 0 && next !== '') {
          debounce.current = setTimeout(
            () => validateValue(next, false, true),
            validationDebounceTime,
          )
        } else validateRendered(next, true)
        return
      }
      // an invalid field turns valid as soon as it changes, unless it emptied a
      // required control
      if (currentValid() !== false) return
      if (controlRef.current?.required && !isFilled(next) && nextDirty) {
        validateRendered(next, false)
        return
      }
      publish({
        state: validityFlags(true),
        error: '',
        errors: [],
        value: next,
        initialValue: initial.current?.value,
      })
    },
    [
      committer,
      currentValid,
      publish,
      validateValue,
      validateRendered,
      validationDebounceTime,
    ],
  )

  // a controlled value the app set: the field follows it, and a field already
  // judged judges it again
  const syncValue = useCallback(
    (next: unknown) => {
      if (!initial.current || sameValue(next, valueRef.current)) return
      latest.current.form?.invalidateSubmit()
      committer.invalidate()
      valueRef.current = next
      setValue(next)
      const nextDirty = !sameValue(next, initial.current?.value)
      dirtyRef.current = nextDirty
      setDirty(nextDirty)
      if (validRef.current !== null) validateRendered(next, true)
    },
    [committer, validateRendered],
  )

  useEffect(
    () => () => {
      committer.invalidate()
      clearTimeout(debounce.current)
    },
    [committer],
  )

  const registerField = form?.registerField
  useEffect(
    () =>
      registerField?.({
        getName: () => (latest.current.disabled ? undefined : latest.current.name),
        getValid: currentValid,
        getValue: () => valueRef.current,
        validate: () => validateValue(valueRef.current, true, false),
        focus: () => controlRef.current?.focus() ?? false,
      }),
    [currentValid, registerField, validateValue],
  )

  const state = useMemo<FieldState>(
    () => ({
      name,
      value,
      error: errors[0] ?? '',
      errors,
      validity: validity.state,
      valid,
      touched,
      dirty,
      filled: isFilled(value),
      focused,
      disabled,
    }),
    [name, value, errors, validity.state, valid, touched, dirty, focused, disabled],
  )

  const controlId = control?.id ?? `${base}-control`
  const label = labels.at(-1)
  const messageIds = messages.map((message) => message.id).join(' ') || undefined
  const messageText =
    messages.flatMap((message) => (message.text ? [message.text] : [])).join(' ') ||
    undefined
  return useMemo(
    () => ({
      state,
      validity,
      controlId,
      labelFor: control?.labelable === false ? undefined : controlId,
      labelId: label?.id,
      labelText: label?.text,
      messageIds,
      messageText,
      registerLabel,
      registerMessage,
      registerControl,
      syncValue,
      focusControl: () => {
        controlRef.current?.focus()
      },
      onFocus,
      onBlur,
      onChange,
    }),
    [
      state,
      validity,
      controlId,
      control?.labelable,
      label?.id,
      label?.text,
      messageIds,
      messageText,
      registerLabel,
      registerMessage,
      registerControl,
      syncValue,
      onFocus,
      onBlur,
      onChange,
    ],
  )
}

// registers a control with the Field it sits in, which reads the value the
// control starts with
export function useFieldControl(
  field: FieldContextValue | null,
  { id, name, value, required, disabled, labelable, input, focus }: FieldControl,
) {
  const initial = useRef(value)
  const handlers = useRef({ input, focus })
  useLayoutEffect(() => {
    handlers.current = { input, focus }
  })
  const registerControl = field?.registerControl
  useLayoutEffect(
    () =>
      registerControl?.({
        id,
        name,
        value: initial.current,
        required,
        disabled,
        labelable,
        input: () => handlers.current.input(),
        focus: () => handlers.current.focus(),
      }),
    [registerControl, id, name, required, disabled, labelable],
  )
  const syncValue = field?.syncValue
  useLayoutEffect(() => syncValue?.(value), [syncValue, value])
}

// the props a web control takes from the Field it sits in
export function fieldControlProps(field: FieldContextValue | null, id?: string) {
  if (!field) return {}
  const { state } = field
  return {
    id: id ?? field.controlId,
    'aria-labelledby': field.labelId,
    'aria-describedby': field.messageIds,
    'aria-invalid': state.valid === false ? true : undefined,
    ...stateAttributes({
      valid: state.valid === true,
      invalid: state.valid === false,
      touched: state.touched,
      dirty: state.dirty,
    }),
  }
}

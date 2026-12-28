import { dispatchPath, Event } from '../../web/dom-events'
import { domInputChecked, inputType } from '../../web/dom-input'
import { domDisabled } from '../../web/dom-state'
import { domOptionSelected, domOptionValue, domSelectOptions } from './dom-select'
import type { PeachInstance } from '../../web/react-client'

const controlTags = new Set(['input', 'textarea', 'select', 'button'])
type FormControl = PeachInstance & { value: string }
export const isFormControl = (node: PeachInstance): node is FormControl =>
  controlTags.has(node.dom?.tag ?? '')
const forms = new WeakSet<object>()
const customErrors = new WeakMap<PeachInstance, string>()
const emptyValidity = {
  valueMissing: false,
  typeMismatch: false,
  patternMismatch: false,
  tooLong: false,
  tooShort: false,
  rangeUnderflow: false,
  rangeOverflow: false,
  stepMismatch: false,
  badInput: false,
  customError: false,
  valid: true,
}

export function formOwner(control: PeachInstance): PeachInstance | undefined {
  const id = control.getAttribute('form')
  if (id !== null)
    return [...control.container.nodes.values()].find(
      (node) => node.dom?.tag === 'form' && node.id === id,
    )
  for (let node = control.parentNode; node && 'dom' in node; node = node.parentNode)
    if (node.dom?.tag === 'form') return node
}

export function formControls(form: PeachInstance) {
  return [...form.container.nodes.values()]
    .filter(
      (node): node is FormControl => isFormControl(node) && formOwner(node) === form,
    )
    .sort((a, b) => (a.compareDocumentPosition(b) & 4 ? -1 : 1))
}

function controlType(control: PeachInstance) {
  return control.dom?.tag === 'button'
    ? control.getAttribute('type')?.toLowerCase() || 'submit'
    : control.dom?.tag === 'input'
      ? inputType(control.dom.props.type)
      : ''
}

export function willValidate(control: PeachInstance) {
  const tag = control.dom?.tag ?? ''
  const type = controlType(control)
  return (
    controlTags.has(tag) &&
    !domDisabled(control) &&
    !['hidden', 'reset', 'button'].includes(type) &&
    !(
      control.readOnly &&
      !['checkbox', 'radio', 'submit', 'range', 'color'].includes(type)
    )
  )
}

export function setCustomValidity(control: PeachInstance, error: string) {
  if (error) customErrors.set(control, String(error))
  else customErrors.delete(control)
}

export function validity(control: PeachInstance): ValidityState {
  const flags = { ...emptyValidity }
  const { tag, props } = control.dom ?? {}
  if (!tag || !props) return flags
  const type = controlType(control)
  const value = isFormControl(control) ? control.value : ''
  if (tag === 'input' && type === 'radio' && control.name) {
    // a required radio makes its whole group miss a value until one is checked
    const form = formOwner(control)
    for (const node of control.container.nodes.values()) {
      if (
        node.dom?.tag !== 'input' ||
        node.name !== control.name ||
        controlType(node) !== 'radio' ||
        formOwner(node) !== form
      )
        continue
      if (domInputChecked(node)) {
        flags.valueMissing = false
        break
      }
      if (node.hasAttribute('required')) flags.valueMissing = true
    }
  } else if (control.hasAttribute('required') && type !== 'hidden' && tag !== 'button') {
    if (type === 'checkbox' || type === 'radio')
      flags.valueMissing = !domInputChecked(control)
    else flags.valueMissing = value === ''
  }
  if (value && type === 'email') {
    const emails = control.hasAttribute('multiple') ? value.split(',') : [value]
    flags.typeMismatch = emails.some(
      (email) =>
        !/^[a-z\d.!#$%&'*+/=?^_`{|}~-]+@[a-z\d](?:[a-z\d-]*[a-z\d])?(?:\.[a-z\d](?:[a-z\d-]*[a-z\d])?)*$/i.test(
          email.trim(),
        ),
    )
  } else if (value && type === 'url') flags.typeMismatch = !URL.canParse(value)
  const pattern = control.getAttribute('pattern')
  if (
    value &&
    pattern !== null &&
    ['text', 'search', 'tel', 'url', 'email', 'password'].includes(type)
  ) {
    try {
      flags.patternMismatch = !new RegExp('^(?:' + pattern + ')$', 'v').test(value)
    } catch (error) {
      if (!(error instanceof SyntaxError)) throw error
    }
  }
  if (value && ['number', 'range'].includes(type)) {
    const numeric = Number(value)
    const min = control.getAttribute('min')
    const max = control.getAttribute('max')
    const step = control.getAttribute('step')
    if (Number.isFinite(numeric)) {
      flags.rangeUnderflow = min !== null && min !== '' && numeric < Number(min)
      flags.rangeOverflow = max !== null && max !== '' && numeric > Number(max)
      const increment = Number(step) > 0 ? Number(step) : 1
      const quotient =
        (numeric - Number(min ?? control.getAttribute('value') ?? 0)) / increment
      flags.stepMismatch =
        step !== 'any' &&
        Number.isFinite(quotient) &&
        Math.abs(quotient - Math.round(quotient)) > 1e-7
    }
  }
  flags.customError = customErrors.has(control)
  flags.valid = !Object.entries(flags).some(([name, flag]) => name !== 'valid' && flag)
  return flags
}

export function validationMessage(control: PeachInstance) {
  if (!willValidate(control)) return ''
  const state = validity(control)
  if (state.customError) return customErrors.get(control)!
  if (state.valueMissing) {
    if (controlType(control) === 'checkbox')
      return 'Please check this box if you want to proceed.'
    if (controlType(control) === 'radio') return 'Please select one of these options.'
    if (control.dom?.tag === 'select') return 'Please select an item in the list.'
    return 'Please fill out this field.'
  }
  if (state.patternMismatch) return 'Please match the requested format.'
  if (state.typeMismatch)
    return controlType(control) === 'url'
      ? 'Please enter a URL.'
      : 'Please enter an email address.'
  if (state.rangeUnderflow)
    return 'Value must be greater than or equal to ' + control.getAttribute('min') + '.'
  if (state.rangeOverflow)
    return 'Value must be less than or equal to ' + control.getAttribute('max') + '.'
  if (state.stepMismatch) return 'Please enter a valid value.'
  return ''
}

function isFormPathNode(candidate: unknown): candidate is PeachInstance {
  return typeof candidate === 'object' && candidate !== null && 'dom' in candidate
}

export function validateForm(element: PeachInstance, interactive = false) {
  const fields = element.dom?.tag === 'form' ? formControls(element) : [element]
  let valid = true
  let focus: PeachInstance | undefined
  for (const field of fields) {
    if (!willValidate(field) || validity(field).valid) continue
    valid = false
    const invalid = new Event('invalid', { cancelable: true })
    invalid.isTrusted = true
    dispatchPath(invalid, field, isFormPathNode)
    if (!invalid.defaultPrevented) focus ??= field
  }
  if (interactive) focus?.focus()
  return valid
}

export function verifySubmitter(form: PeachInstance, submitter: PeachInstance) {
  if (
    (submitter.dom?.tag !== 'button' && submitter.dom?.tag !== 'input') ||
    !['submit', 'image'].includes(controlType(submitter))
  )
    throw new TypeError('The submitter must be a submit button.')
  if (formOwner(submitter) !== form)
    throw new DOMException('The submitter is not owned by this form.', 'NotFoundError')
}

class FormDataEvent extends Event {
  readonly formData: FormData
  constructor(type: string, init: EventInit & { formData: FormData }) {
    super(type, init)
    this.formData = init.formData
  }
}

export function fillFormData(
  data: FormData,
  form: PeachInstance,
  submitter?: PeachInstance | null,
) {
  if (submitter) verifySubmitter(form, submitter)
  for (const control of formControls(form)) {
    const { name } = control
    const type = controlType(control)
    if (!name || domDisabled(control)) continue
    if (
      type === 'reset' ||
      type === 'button' ||
      ((type === 'submit' || type === 'image') && control !== submitter)
    )
      continue
    if (type === 'checkbox' || type === 'radio') {
      if (domInputChecked(control)) data.append(name, control.value)
    } else if (type === 'submit' || type === 'image') {
      data.append(name, String(control.dom?.props.value ?? ''))
    } else if (control.dom?.tag === 'select') {
      for (const option of domSelectOptions(control))
        if (
          domOptionSelected(control, option) &&
          !domDisabled(option) &&
          !option.hasAttribute('disabled')
        )
          data.append(name, domOptionValue(option))
    } else data.append(name, control.value)
  }
  const event = new FormDataEvent('formdata', { bubbles: true, formData: data })
  event.isTrusted = true
  dispatchPath(event, form, isFormPathNode)
}

export function registerDOMForm(form: PeachInstance) {
  forms.add(form)
}

function isForm(value: unknown): value is PeachInstance {
  return typeof value === 'object' && value !== null && forms.has(value)
}

export function installDOMFormData() {
  const Base = globalThis.FormData
  class NativeFormData extends Base {
    constructor(form?: unknown, submitter?: PeachInstance | null) {
      super()
      if (form === undefined) return
      if (!isForm(form)) throw new TypeError('Expected a form element.')
      fillFormData(this, form, submitter)
    }
  }
  // bun's FormData carries a toJSON that browsers lack, so a fetch client that
  // picks JSON bodies by toJSON would stringify the form instead of sending it
  Object.defineProperty(NativeFormData.prototype, 'toJSON', { value: undefined })
  Object.assign(globalThis, { FormData: NativeFormData, FormDataEvent })
}

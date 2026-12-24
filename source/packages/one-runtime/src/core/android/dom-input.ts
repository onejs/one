import { containerListeners, sendNativeContainer } from '../../ios/container-events'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import {
  isCheckable,
  isDateInput,
  isTextInput,
  type DOMTextInputSpec,
  type InputType,
} from '../../web/dom-input'
import { clearTextInputListener, setTextInputListener } from '../native/text-input-events'
import type { PeachCore, PeachNode } from '../../web/coreContract'

const fields = new Map<PeachNode, DOMTextInputSpec>()
// the native control an input with no text mounts
const controls = new Map<
  PeachNode,
  'androidDateInput' | 'androidRangeInput' | 'androidCheckable'
>()
const selects = new Set<PeachNode>()
const keyboardTypes: Record<string, string> = {
  numeric: 'number-pad',
  number: 'numeric',
  decimal: 'decimal-pad',
  tel: 'phone-pad',
  email: 'email-address',
  url: 'url',
}

export function supportsAndroidInput(type: InputType) {
  return isTextInput(type) || isDateInput(type) || isCheckable(type) || type === 'range'
}

export const configureAndroidSelect: NonNullable<PeachCore['configureSelect']> = (
  node,
  spec,
  change,
) => {
  selects.add(node)
  containerListeners.set(node, ({ event, payload }) => {
    const { key, eventCount } = payload
    if (event === 'change' && typeof key === 'string' && typeof eventCount === 'number')
      change(key, eventCount)
  })
  const record = new ContainerRecord(ContainerKind.androidSelect)
    .flag(true)
    .string(spec.selection)
    .string(spec.label)
    .flag(spec.disabled)
    .number(spec.acknowledged)
    .count(spec.options.length)
  for (const option of spec.options)
    record.string(option.key).string(option.label).flag(option.disabled)
  sendNativeContainer(node, 'androidSelect', record.bytes())
}

export const configureAndroidInput: NonNullable<PeachCore['configureInput']> = (
  node,
  spec,
  _serialized,
  change,
  focus,
  selection,
  submit,
  paste,
) => {
  if (spec.kind === 'checkbox' || spec.kind === 'radio') {
    const kind = 'androidCheckable'
    if (fields.has(node) || (controls.get(node) ?? kind) !== kind) clearAndroidInput(node)
    controls.set(node, kind)
    const record = new ContainerRecord(ContainerKind[kind])
      .flag(true)
      .flag(spec.kind === 'radio')
      .flag(spec.value)
      .flag(spec.disabled)
      .color(spec.tint)
    sendNativeContainer(node, kind, record.bytes())
    return
  }
  if (spec.kind === 'date' || spec.kind === 'range') {
    const kind = spec.kind === 'date' ? 'androidDateInput' : 'androidRangeInput'
    if (fields.has(node) || (controls.get(node) ?? kind) !== kind) clearAndroidInput(node)
    controls.set(node, kind)
    containerListeners.set(node, ({ event, payload }) => {
      const { value, eventCount, revision } = payload
      if (
        event === 'change' &&
        typeof value === 'number' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      )
        change(value, eventCount, revision)
    })
    const record = new ContainerRecord(ContainerKind[kind])
      .flag(true)
      .number(spec.revision)
      .number(spec.acknowledged)
      .number(spec.value)
    if (spec.kind === 'date')
      record
        .optionalNumber(spec.min)
        .optionalNumber(spec.max)
        .string(spec.components)
        .string(spec.label)
    else
      record
        .number(spec.min)
        .number(spec.max)
        .number(spec.step)
        .string(spec.label)
        .string(spec.valueText)
        .color(spec.tint)
    sendNativeContainer(node, kind, record.flag(spec.disabled).bytes())
    return
  }
  if (!('focus' in spec)) return
  if (controls.has(node)) clearAndroidInput(node)
  const previous = fields.get(node)
  fields.set(node, spec)
  const command = (name: string, args: unknown[] = []) =>
    __peachCall('textInputCommand', node, name, JSON.stringify(args))
  setTextInputListener(node, (name, payload) => {
    if (name === 'paste' && Array.isArray(payload.items)) return paste?.(payload.items)
    if (name === 'focus' || name === 'blur') {
      focus(name === 'focus', spec.focus.acknowledged + 1, spec.focus.revision)
    } else if (name === 'selectionChange') {
      const range = payload.selection
      if (
        range &&
        typeof range === 'object' &&
        'start' in range &&
        'end' in range &&
        typeof range.start === 'number' &&
        typeof range.end === 'number'
      )
        selection(range.start, range.end, spec.selection.revision)
    } else if (name === 'submitEditing') submit()
  })

  const multiline = spec.kind === 'textarea'
  __peachCall(
    'textInput',
    node,
    JSON.stringify({
      domRevision: spec.revision,
      text: spec.value,
      mostRecentEventCount: spec.acknowledged,
      placeholder: spec.placeholder,
      accessibilityLabel: spec.label,
      multiline,
      editable: !spec.disabled,
      readOnly: spec.readOnly,
      maxLength: spec.maxLength,
      keyboardType: keyboardTypes[spec.inputMode || spec.type],
      showSoftInputOnFocus: spec.inputMode !== 'none',
      secureTextEntry: spec.kind === 'password',
      autoCapitalize: spec.autoCapitalize,
      autoCorrect: spec.autoCorrect ?? spec.spellCheck,
      autoComplete: spec.autoComplete,
      returnKeyType: spec.enterKeyHint || (spec.type === 'search' ? 'search' : undefined),
      submitBehavior: multiline && !spec.enterKeyHint ? 'newline' : 'submit',
      cursorColor: spec.tint,
    }),
  )
  if (previous?.selection.revision !== spec.selection.revision) {
    const { start, end } = spec.selection
    command('setTextAndSelection', [spec.acknowledged, null, start, end])
  }
  if (spec.focus.value !== (previous?.focus.value ?? false))
    command(spec.focus.value ? 'focus' : 'blur')
}

export function clearAndroidInput(node: PeachNode) {
  if (selects.delete(node)) {
    containerListeners.delete(node)
    sendNativeContainer(
      node,
      'androidSelect',
      new ContainerRecord(ContainerKind.androidSelect).flag(false).bytes(),
    )
  }
  const control = controls.get(node)
  if (control) {
    controls.delete(node)
    containerListeners.delete(node)
    sendNativeContainer(
      node,
      control,
      new ContainerRecord(ContainerKind[control]).flag(false).bytes(),
    )
  }
  if (!fields.delete(node)) return
  clearTextInputListener(node)
  __peachCall('textInputRelease', node)
}

import { containerListeners, sendNativeContainer } from '../../ios/container-events'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import {
  isCheckable,
  isTextInput,
  type DOMInputSpec,
  type DOMTextInputSpec,
  type InputType,
} from '../../web/dom-input'
import { clearTextInputListener, setTextInputListener } from './text-input-events'
import type { DOMInputEvents, PeachCore, PeachNode } from '../../web/coreContract'

const fields = new Map<
  PeachNode,
  'checkable' | 'select' | { focus: DOMTextInputSpec['focus']; selectionRevision: number }
>()

const keyboardTypes: Record<string, string> = {
  numeric: 'number-pad',
  number: 'numeric',
  decimal: 'decimal-pad',
  tel: 'phone-pad',
  email: 'email-address',
  url: 'url',
  search: 'web-search',
}

export function supportsNativeInput(type: InputType) {
  return isTextInput(type) || isCheckable(type)
}

export function hasNativeInput(node: PeachNode) {
  return fields.has(node)
}

export function clearNativeInput(node: PeachNode) {
  const field = fields.get(node)
  if (!field) return
  fields.delete(node)
  if (typeof field === 'string') {
    const kind = field === 'select' ? 'domSelect' : 'domCheckable'
    if (field === 'select') containerListeners.delete(node)
    sendNativeContainer(
      node,
      kind,
      new ContainerRecord(ContainerKind[kind]).flag(false).bytes(),
    )
    return
  }
  clearTextInputListener(node)
  __peachCall('textInputRelease', node)
}

export const configureNativeSelect: NonNullable<PeachCore['configureSelect']> = (
  node,
  spec,
  change,
) => {
  fields.set(node, 'select')
  containerListeners.set(node, ({ event, payload }) => {
    const { key, eventCount } = payload
    if (event === 'change' && typeof key === 'string' && typeof eventCount === 'number')
      change(key, eventCount)
  })
  const record = new ContainerRecord(ContainerKind.domSelect)
    .flag(true)
    .string(spec.selection)
    .string(spec.label)
    .flag(spec.disabled)
    .number(spec.acknowledged)
    .count(spec.options.length)
  for (const option of spec.options)
    record.string(option.key).string(option.label).flag(option.disabled)
  sendNativeContainer(node, 'domSelect', record.bytes())
}

export const configureDesktopInput: NonNullable<PeachCore['configureInput']> = (
  node,
  spec,
  _serialized,
  ...events
) => {
  configureNativeInput(node, spec, 'desktop', ...events)
}

export function configureNativeInput(
  node: PeachNode,
  spec: DOMInputSpec,
  host: 'android' | 'desktop',
  ...[change, focus, selection, submit, paste]: DOMInputEvents
) {
  const android = host === 'android'
  let previous = fields.get(node)
  if (spec.kind === 'checkbox' || spec.kind === 'radio') {
    if (previous && previous !== 'checkable') clearNativeInput(node)
    fields.set(node, 'checkable')
    const record = new ContainerRecord(ContainerKind.domCheckable)
      .flag(true)
      .flag(spec.kind === 'radio')
      .flag(spec.value)
      .flag(spec.disabled)
      .color(spec.tint)
    if (!android) record.string(spec.label).string(spec.hint)
    sendNativeContainer(node, 'domCheckable', record.bytes())
    return
  }
  if (!('focus' in spec)) return
  if (typeof previous === 'string') {
    clearNativeInput(node)
    previous = undefined
  }
  const { revision, start, end } = spec.selection
  fields.set(node, { focus: spec.focus, selectionRevision: revision })
  let focusCount = spec.focus.acknowledged
  setTextInputListener(node, (name, payload) => {
    if (name === 'paste' && Array.isArray(payload.items)) return paste?.(payload.items)
    if (
      name === 'change' &&
      !android &&
      typeof payload.text === 'string' &&
      typeof payload.eventCount === 'number'
    ) {
      change(payload.text, payload.eventCount, spec.revision)
    } else if (name === 'focus' || name === 'blur') {
      focus(name === 'focus', ++focusCount, spec.focus.revision)
    } else if (name === 'selectionChange') {
      const range = payload.selection
      if (
        range &&
        typeof range === 'object' &&
        'start' in range &&
        'end' in range &&
        typeof range.start === 'number' &&
        typeof range.end === 'number'
      ) {
        selection(range.start, range.end, revision)
      }
    } else if (name === 'submitEditing') submit()
  })

  const multiline = spec.kind === 'textarea'
  __peachCall(
    'textInput',
    node,
    JSON.stringify({
      text: spec.value,
      mostRecentEventCount: spec.acknowledged,
      domRevision: spec.revision,
      placeholder: !android && spec.cssPlaceholder ? '' : spec.placeholder,
      accessibilityLabel: spec.label,
      multiline,
      editable: !spec.disabled && (android || !spec.readOnly),
      maxLength: spec.maxLength,
      secureTextEntry: spec.kind === 'password',
      keyboardType: keyboardTypes[spec.inputMode || spec.type],
      showSoftInputOnFocus: spec.inputMode !== 'none',
      autoCapitalize: spec.autoCapitalize,
      autoCorrect: spec.autoCorrect ?? (android ? spec.spellCheck : undefined),
      submitBehavior: multiline && !spec.enterKeyHint ? 'newline' : 'submit',
      ...(android
        ? {
            selectionRevision: revision,
            selectionStart: start,
            selectionEnd: end,
            readOnly: spec.readOnly,
            numericOnly: spec.type === 'number' || undefined,
            autoComplete: spec.autoComplete,
            returnKeyType:
              spec.enterKeyHint || (spec.type === 'search' ? 'search' : undefined),
            cursorColor: spec.tint,
            lineHeight: spec.lineHeight,
          }
        : {
            rows: spec.rows,
            autoFocus: spec.focus.value,
            disabled: spec.disabled,
            spellCheck: spec.spellCheck,
          }),
    }),
  )

  const command = (name: string, args: unknown[] = []) =>
    __peachCall('textInputCommand', node, name, JSON.stringify(args))
  if (android) {
    if (spec.focus.value !== (previous?.focus.value ?? false))
      command(spec.focus.value ? 'focus' : 'blur')
  } else if (previous) {
    if (previous.focus.revision !== spec.focus.revision)
      command(spec.focus.value ? 'focus' : 'blur')
    if (previous.selectionRevision !== revision)
      command('setTextAndSelection', [spec.acknowledged, spec.value, start, end])
  }
}

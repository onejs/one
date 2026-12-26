import { clearTextInputListener, setTextInputListener } from './text-input-events'
import type { DOMInputEvents, PeachCore, PeachNode } from '../../web/coreContract'
import type { DOMTextInputSpec } from '../../web/dom-input'

const fields = new Map<
  PeachNode,
  { focus: DOMTextInputSpec['focus']; selectionRevision: number }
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

export function hasNativeTextInput(node: PeachNode) {
  return fields.has(node)
}

export function clearNativeTextInput(node: PeachNode) {
  if (!fields.delete(node)) return false
  clearTextInputListener(node)
  return true
}

export const configureDesktopInput: NonNullable<PeachCore['configureInput']> = (
  node,
  spec,
  _serialized,
  ...events
) => {
  if ('focus' in spec) configureNativeTextInput(node, spec, 'desktop', ...events)
}

export function configureNativeTextInput(
  node: PeachNode,
  spec: DOMTextInputSpec,
  host: 'android' | 'desktop',
  ...[change, focus, selection, submit, paste]: DOMInputEvents
) {
  const android = host === 'android'
  const previous = fields.get(node)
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
            domRevision: spec.revision,
            readOnly: spec.readOnly,
            autoComplete: spec.autoComplete,
            returnKeyType:
              spec.enterKeyHint || (spec.type === 'search' ? 'search' : undefined),
            cursorColor: spec.tint,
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
    if (previous?.selectionRevision !== revision)
      command('setTextAndSelection', [spec.acknowledged, null, start, end])
    if (spec.focus.value !== (previous?.focus.value ?? false))
      command(spec.focus.value ? 'focus' : 'blur')
  } else if (previous) {
    if (previous.focus.revision !== spec.focus.revision)
      command(spec.focus.value ? 'focus' : 'blur')
    if (previous.selectionRevision !== revision)
      command('setTextAndSelection', [spec.acknowledged, spec.value, start, end])
  }
}

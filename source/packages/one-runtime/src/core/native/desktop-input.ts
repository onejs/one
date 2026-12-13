import { clearTextInputListener, setTextInputListener } from './text-input-events'
import type { PeachCore, PeachNode } from '../../web/coreContract'

const fields = new Map<PeachNode, { focusRevision: number; selectionRevision?: number }>()

export const configureDesktopInput: NonNullable<PeachCore['configureInput']> = (
  node,
  spec,
  _serialized,
  change,
  focusChange,
  selectionChange,
  submit,
  paste,
) => {
  if (spec.kind !== 'text' && spec.kind !== 'password' && spec.kind !== 'textarea') return
  const selection = spec.kind === 'textarea' ? spec.selection : undefined
  const previous = fields.get(node)
  fields.set(node, {
    focusRevision: spec.focus.revision,
    selectionRevision: selection?.revision,
  })
  let focusCount = spec.focus.acknowledged
  setTextInputListener(node, (name, payload) => {
    if (name === 'paste' && Array.isArray(payload.items)) return paste?.(payload.items)
    if (
      name === 'change' &&
      typeof payload.text === 'string' &&
      typeof payload.eventCount === 'number'
    ) {
      change(payload.text, payload.eventCount, spec.revision)
    } else if (name === 'focus' || name === 'blur') {
      focusChange(name === 'focus', ++focusCount, spec.focus.revision)
    } else if (name === 'selectionChange' && selection) {
      const value = payload.selection
      if (
        value &&
        typeof value === 'object' &&
        'start' in value &&
        'end' in value &&
        typeof value.start === 'number' &&
        typeof value.end === 'number'
      ) {
        selectionChange(value.start, value.end, selection.revision)
      }
    } else if (name === 'submitEditing') {
      submit()
    }
  })
  __peachCall(
    'textInput',
    node,
    JSON.stringify({
      text: spec.value,
      placeholder: spec.cssPlaceholder ? '' : spec.placeholder,
      accessibilityLabel: spec.label,
      inspectPaste: spec.inspectPaste,
      multiline: spec.kind === 'textarea',
      rows: spec.rows,
      secureTextEntry: spec.kind === 'password',
      editable: !spec.disabled && (spec.kind !== 'textarea' || !spec.readOnly),
      maxLength: spec.kind === 'textarea' ? spec.maxLength : undefined,
      mostRecentEventCount: spec.acknowledged,
      autoFocus: spec.focus.value,
      submitBehavior:
        spec.kind === 'textarea' && !spec.enterKeyHint ? 'newline' : 'submit',
    }),
  )
  if (previous && previous.focusRevision !== spec.focus.revision) {
    __peachCall('textInputCommand', node, spec.focus.value ? 'focus' : 'blur', '[]')
  }
  if (selection && previous && previous.selectionRevision !== selection.revision) {
    __peachCall(
      'textInputCommand',
      node,
      'setTextAndSelection',
      JSON.stringify([spec.acknowledged, spec.value, selection.start, selection.end]),
    )
  }
}

export function clearDesktopInput(node: PeachNode) {
  fields.delete(node)
  clearTextInputListener(node)
}

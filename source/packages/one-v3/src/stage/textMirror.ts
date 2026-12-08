import type { StageTextEvent } from './protocol'
import type { DOMTextSelection, DOMTextState } from '@one/runtime/web/text-contract'

export type StageTextMirror = ReturnType<typeof createTextMirror>

function editKind(
  event: InputEvent,
): Extract<StageTextEvent, { type: 'text-edit' }>['kind'] {
  const { inputType } = event
  if (
    event.isComposing ||
    inputType === 'insertFromComposition' ||
    inputType === 'insertCompositionText' ||
    inputType === 'deleteCompositionText'
  )
    return 'insertCompositionText'
  if (inputType.startsWith('insertFromPaste')) return 'insertFromPaste'
  if (inputType === 'insertLineBreak' || inputType === 'insertParagraph')
    return 'insertLineBreak'
  if (inputType.endsWith('Backward')) return 'deleteContentBackward'
  if (inputType.startsWith('delete')) return 'deleteContentForward'
  return 'insertText'
}

export function createTextMirror(
  tag: 'input' | 'textarea',
  send: (event: StageTextEvent) => number,
) {
  const element = document.createElement(tag)
  element.tabIndex = -1
  Object.assign(element.style, {
    boxSizing: 'border-box',
    border: '0',
    margin: '0',
    opacity: '0',
    pointerEvents: 'auto',
    resize: 'none',
  })
  let revision = 0
  let composing = false
  let pasted: string | undefined
  let lastSelection: DOMTextSelection | null = null
  const selection = (): DOMTextSelection | null => {
    const { selectionStart: start, selectionEnd: end, selectionDirection } = element
    return start === null || end === null
      ? null
      : { start, end, direction: selectionDirection ?? 'none' }
  }
  const selectionChanged = () => {
    if (composing || document.activeElement !== element) return
    const range = selection()
    if (
      !range ||
      (range.start === lastSelection?.start &&
        range.end === lastSelection.end &&
        range.direction === lastSelection.direction)
    )
      return
    lastSelection = range
    revision = send({ type: 'text-selection', selection: range })
  }
  element.addEventListener('select', selectionChanged)
  element.addEventListener('selectionchange', selectionChanged)
  const eventTarget: HTMLElement = element
  eventTarget.addEventListener('paste', (event) => {
    pasted = event.clipboardData?.getData('text/plain')
  })
  element.addEventListener('input', (event) => {
    const kind = event instanceof InputEvent ? editKind(event) : 'insertText'
    const data = event instanceof InputEvent ? event.data : null
    lastSelection = selection()
    revision = send({
      type: 'text-edit',
      state: { value: element.value, selection: lastSelection },
      kind,
      data: data ?? (kind === 'insertFromPaste' ? (pasted ?? null) : null),
    })
    pasted = undefined
  })
  for (const phase of [
    'compositionstart',
    'compositionupdate',
    'compositionend',
  ] as const)
    eventTarget.addEventListener(phase, (event) => {
      composing = phase !== 'compositionend'
      revision = send({ type: 'text-composition', phase, data: event.data })
      if (!composing) selectionChanged()
    })
  return {
    element,
    sync(state: DOMTextState, acknowledged: number) {
      // a worker snapshot may predate input already applied by the browser
      if (composing || acknowledged < revision) return
      if (element.value !== state.value) element.value = state.value
      const range = state.selection
      const current = selection()
      if (
        range &&
        current &&
        (range.start !== current.start ||
          range.end !== current.end ||
          range.direction !== current.direction)
      )
        element.setSelectionRange(range.start, range.end, range.direction)
      lastSelection = selection()
    },
  }
}

export const textEditTypes = [
  'insertText',
  'insertLineBreak',
  'deleteContentBackward',
  'deleteContentForward',
  'insertFromPaste',
  'insertCompositionText',
] as const
export const compositionEvents = [
  'compositionstart',
  'compositionupdate',
  'compositionend',
] as const
export const TextFlag = { selectable: 1, multiline: 2, readOnly: 4, disabled: 8 } as const
export type DOMTextSelection = {
  start: number
  end: number
  direction: 'none' | 'forward' | 'backward'
}
export type DOMTextState = { value: string; selection: DOMTextSelection | null }

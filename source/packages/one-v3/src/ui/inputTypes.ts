import type { PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'

export type InputValueChangeReason = 'input' | 'form-reset'
export type InputValueChangeDetails = ChangeDetails<InputValueChangeReason>

export type InputState = {
  disabled: boolean
  readOnly: boolean
  required: boolean
  focused: boolean
  filled: boolean
}

export type InputMode =
  | 'none'
  | 'text'
  | 'decimal'
  | 'numeric'
  | 'tel'
  | 'search'
  | 'email'
  | 'url'

type EnterKeyHint = 'enter' | 'done' | 'go' | 'next' | 'previous' | 'search' | 'send'

// the props both halves take, as the HTML attributes name them; iOS reads the
// keyboard, capitalization, correction, autofill and return key from them, and
// the form props have no iOS counterpart
export type TextControlOwnProps = {
  value?: string
  defaultValue?: string
  onValueChange?: (value: string, details: InputValueChangeDetails) => void
  placeholder?: string
  disabled?: boolean
  readOnly?: boolean
  required?: boolean
  maxLength?: number
  inputMode?: InputMode
  enterKeyHint?: EnterKeyHint
  autoComplete?: string
  autoCapitalize?: 'off' | 'none' | 'on' | 'sentences' | 'words' | 'characters'
  autoCorrect?: 'on' | 'off'
  autoFocus?: boolean
  name?: string
  form?: string
}

export type InputOwnProps = TextControlOwnProps & {
  type?: 'text' | 'password' | 'email' | 'url' | 'tel' | 'search' | 'number'
}

type TextAreaOwnProps = TextControlOwnProps & {
  rows?: number
  onPasteItems?: (event: import('./paste').TextAreaPasteEvent) => void
}

// a part's own props over the element's, on both platforms
export type ControlProps<Own> = Omit<
  PartProps<InputState>,
  keyof Own | 'onChange' | 'children'
> &
  Own

export type InputProps = ControlProps<InputOwnProps>
export type TextAreaProps = ControlProps<TextAreaOwnProps>

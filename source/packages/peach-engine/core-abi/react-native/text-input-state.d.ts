import type { HostInstance } from 'react-native'
import type { PeachInstance } from '@one/runtime/web/react-client'

type TextInputHost = HostInstance | PeachInstance

declare const TextInputState: {
  currentlyFocusedInput(): TextInputHost | null | undefined
  currentlyFocusedField(): number | null | undefined
  focusInput(textField: TextInputHost | null | undefined): void
  blurInput(textField: TextInputHost | null | undefined): void
  focusField(textFieldID: number | null | undefined): void
  blurField(textFieldID: number | null | undefined): void
  focusTextInput(textField: TextInputHost | null | undefined): void
  blurTextInput(textField: TextInputHost | null | undefined): void
  registerInput(textField: TextInputHost): void
  unregisterInput(textField: TextInputHost): void
  isTextInput(textField: TextInputHost): boolean
}

export default TextInputState

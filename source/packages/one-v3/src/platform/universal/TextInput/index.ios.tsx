import { useImperativeHandle, type Ref } from 'react'
import { SecureField, TextField } from '../../generated/Controls.native'
import { useNativeState } from '../../syncNativeState'
import {
  applyMaxLength,
  autoCompleteToTextContentType,
  iosKeyboardType,
  iosSubmitLabel,
  useTextInputFocus,
} from './textInputShared'
import {
  textInputChangeEvent,
  type TextInputProps,
  type TextInputRef,
} from './textInputTypes'
import type { TextFieldProps as SwiftTextFieldProps } from '../../generated/controlTypes'

export function TextInput({
  ref,
  value,
  onChange,
  placeholder,
  autoFocus,
  readOnly,
  multiline,
  autoCapitalize,
  autoCorrect,
  inputMode,
  enterKeyHint,
  onSubmit,
  onFocus,
  onBlur,
  defaultValue,
  'data-testid': testID,
  'aria-label': label,
  'aria-description': hint,
  style,
  type = 'text',
  autoComplete,
  maxLength,
}: TextInputProps & { ref?: Ref<TextInputRef> }) {
  const editable = !readOnly
  const secure = type === 'password'

  const fallback = useNativeState(defaultValue ?? '')
  const state = value ?? fallback

  const { focused, focusRevision, focus, blur, isFocused, handleFocusChange } =
    useTextInputFocus({ autoFocus, editable, onFocus, onBlur })
  useImperativeHandle(
    ref,
    () => ({
      focus,
      blur,
      clear: () => {
        state.set('')
      },
      isFocused,
      setSelection: (start: number, end?: number) => {
        void start
        void end
        console.warn(
          secure
            ? "TextInput.setSelection() was ignored: SwiftUI's SecureField doesn't expose " +
                'programmatic selection. Remove `type="password"` if you need to apply ' +
                'selection changes.'
            : 'TextInput.setSelection() is not supported on iOS yet: it needs a ' +
                'UITextField-backed field. This call was ignored.',
        )
        return Promise.resolve()
      },
    }),
    [secure, state],
  )

  const handleTextChange = (text: string) => {
    // the generated field has no native maxLength clamp, so over-length
    // keystrokes converge on the controlled round-trip instead of in-host.
    const next = applyMaxLength(text, maxLength)
    if (next !== text) state.set(next)
    onChange?.(textInputChangeEvent(next))
  }

  const handleSubmit = () => {
    onSubmit?.(state.value)
  }

  const fieldProps: Omit<SwiftTextFieldProps, 'axis' | 'revision'> = {
    text: state,
    onTextChange: handleTextChange,
    focused,
    onFocusChange: handleFocusChange,
    focusRevision,
    onSubmit: onSubmit ? handleSubmit : undefined,
    prompt: placeholder,
    swiftStyle: {
      disabled: !editable,
      submitLabel: enterKeyHint ? iosSubmitLabel(enterKeyHint) : undefined,
      textInputAutocapitalization: autoCapitalize === 'none' ? 'never' : autoCapitalize,
      autocorrectionDisabled: autoCorrect === false,
      keyboardType: inputMode ? iosKeyboardType(inputMode) : undefined,
      textContentType: autoCompleteToTextContentType(autoComplete),
    },
    testID,
    accessibilityLabel: label,
    accessibilityHint: hint,
    style,
  }

  if (secure) {
    return <SecureField {...fieldProps} />
  }
  return <TextField {...fieldProps} axis={multiline ? 'vertical' : 'horizontal'} />
}

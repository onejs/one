import type {
  ColorValue,
  StyleProp,
  TextStyle,
  ViewStyle,
} from '../../../style/nativeStyleTypes'
import type { NativeState } from '../../syncNativeState'
import type { WebViewProps } from '../../viewAttributes'

export type TextInputChangeEvent = {
  target: { value: string }
  currentTarget: { value: string }
}

export function textInputChangeEvent(value: string): TextInputChangeEvent {
  const target = { value }
  return { target, currentTarget: target }
}

// selection range, matching React Native's `selection` prop shape.
export type TextInputSelection = {
  start: number
  end?: number
}

// imperative handle, mirroring Expo's TextInput ref surface.
export type TextInputRef = {
  focus: () => void
  blur: () => void
  clear: () => void
  isFocused: () => boolean
  setSelection: (start: number, end?: number) => Promise<void>
}

export type TextInputProps = Omit<WebViewProps, 'style' | 'children' | 'hitSlop'> & {
  value?: NativeState<string>
  defaultValue?: string
  onChange?: (event: TextInputChangeEvent) => void
  placeholder?: string
  autoFocus?: boolean
  readOnly?: boolean
  // native multiline scrolls inside the field height (default 56); web grows.
  multiline?: boolean
  // web only.
  rows?: number
  // native iOS converges on the controlled round-trip; Android and web clamp
  // in-host.
  maxLength?: number
  type?: 'text' | 'password'
  inputMode?: 'decimal' | 'email' | 'none' | 'numeric' | 'search' | 'tel' | 'text' | 'url'
  autoCapitalize?: 'none' | 'sentences' | 'words' | 'characters'
  autoCorrect?: boolean
  // iOS and web; ignored on Android.
  autoComplete?: string
  enterKeyHint?: 'enter' | 'done' | 'go' | 'next' | 'previous' | 'search' | 'send'
  onSubmit?: (text: string) => void
  onFocus?: () => void
  onBlur?: () => void
  // web only.
  onContentSizeChange?: (size: { width: number; height: number }) => void
  // web only.
  onSelectionChange?: (selection: { start: number; end: number }) => void
  // web only.
  selection?: NativeState<TextInputSelection>
  // web only.
  selectTextOnFocus?: boolean
  // web only.
  selectionColor?: ColorValue
  // web only.
  selectionHandleColor?: ColorValue
  // web only.
  cursorColor?: ColorValue
  // web only.
  caretHidden?: boolean
  // Android and web; ignored on iOS.
  textAlign?: 'auto' | 'left' | 'right' | 'center' | 'justify'
  // web only; native font styling is a follow-up.
  textStyle?: StyleProp<TextStyle>
  style?: StyleProp<ViewStyle>
  // accepted for React Native parity; ignored on every platform.
  underlineColorAndroid?: ColorValue
}

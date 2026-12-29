import {
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type ChangeEvent,
  type CSSProperties,
  type Ref,
} from 'react'
import { useNativeState, useSyncValue } from '../../syncNativeState'
import { viewAttributes } from '../../viewAttributes'
import { domStyle } from '../../web/DomView'
import type { TextInputProps, TextInputRef } from './textInputTypes'

// web draws an input or a textarea, so no web bundle needs react-native-web.
// the reset matches the one react-native-web gave these fields, so layouts
// built against it keep their size.
const RESET: CSSProperties = {
  appearance: 'none',
  backgroundColor: 'transparent',
  borderStyle: 'solid',
  borderWidth: 0,
  borderColor: 'black',
  borderRadius: 0,
  boxSizing: 'border-box',
  font: '14px system-ui, -apple-system, sans-serif',
  margin: 0,
  padding: 0,
  resize: 'none',
}

const DEFAULT: CSSProperties = {
  padding: 8,
  borderWidth: 1,
  borderColor: '#d1d5db',
  borderRadius: 6,
}

// ::placeholder and ::selection take no inline style, so one shared rule
// reads the colors from custom properties on each field.
const PSEUDO_RULES = `[data-one-text-input]::placeholder{color:var(--one-placeholder, #6b7280)}[data-one-text-input="selection"]::selection{background-color:var(--one-selection)}`

export function TextInput({
  ref,
  value,
  onChange,
  placeholder,
  autoFocus,
  readOnly,
  multiline,
  autoCapitalize,
  autoCorrect = true,
  autoComplete,
  inputMode,
  enterKeyHint,
  onSubmit,
  onFocus,
  onBlur,
  onContentSizeChange,
  onSelectionChange,
  selection,
  selectTextOnFocus,
  defaultValue,
  rows,
  style,
  textStyle,
  type = 'text',
  maxLength,
  caretHidden,
  selectionColor,
  cursorColor,
  textAlign,
  ...props
}: TextInputProps & { ref?: Ref<TextInputRef> }) {
  const [focused, setFocused] = useState(false)
  const fallback = useNativeState(defaultValue ?? '')
  const state = value ?? fallback
  const text = useSyncValue(state)

  const innerRef = useRef<HTMLInputElement & HTMLTextAreaElement>(null)
  useImperativeHandle(
    ref,
    () => ({
      focus: () => {
        innerRef.current?.focus()
      },
      blur: () => {
        innerRef.current?.blur()
      },
      clear: () => {
        state.set('')
      },
      isFocused: () =>
        innerRef.current != null && document.activeElement === innerRef.current,
      setSelection: (start: number, end?: number) => {
        if (selection) selection.set({ start, end })
        else innerRef.current?.setSelectionRange(start, end ?? start)
        return Promise.resolve()
      },
    }),
    [state, selection],
  )

  const selectionValue = useSyncValue(selection)
  useLayoutEffect(() => {
    const node = innerRef.current
    if (!node || !selectionValue) return
    node.setSelectionRange(
      selectionValue.start,
      selectionValue.end ?? selectionValue.start,
    )
  }, [selectionValue])

  const contentSize = useRef({ width: 0, height: 0 })
  useLayoutEffect(() => {
    const node = innerRef.current
    if (!node || !onContentSizeChange) return
    const width = node.scrollWidth
    const height = node.scrollHeight
    if (width === contentSize.current.width && height === contentSize.current.height)
      return
    contentSize.current = { width, height }
    onContentSizeChange({ width, height })
  }, [text, onContentSizeChange])

  const caretColor = caretHidden ? 'transparent' : (cursorColor ?? selectionColor)
  const fieldStyle: CSSProperties & {
    '--one-selection'?: string
  } = {
    ...RESET,
    ...DEFAULT,
    ...(focused && { borderColor: '#3b82f6' }),
    ...(multiline && { minHeight: 80 }),
    ...domStyle(style),
    ...domStyle(textStyle),
    ...(textAlign && textAlign !== 'auto' && { textAlign }),
    ...(caretColor != null && { caretColor: String(caretColor) }),
    ...(selectionColor != null && { '--one-selection': String(selectionColor) }),
  }

  const shared = {
    ref: innerRef,
    'data-one-text-input': selectionColor == null ? '' : 'selection',
    ...viewAttributes(props),
    value: text,
    placeholder,
    autoFocus,
    readOnly,
    maxLength,
    inputMode,
    enterKeyHint,
    autoCapitalize,
    autoCorrect: autoCorrect ? 'on' : 'off',
    spellCheck: autoCorrect,
    autoComplete,
    style: fieldStyle,
    onChange: (event: ChangeEvent<HTMLInputElement | HTMLTextAreaElement>) => {
      const text = event.currentTarget.value
      state.set(text)
      onChange?.(event)
    },
    onFocus: () => {
      setFocused(true)
      if (selectTextOnFocus) innerRef.current?.select()
      onFocus?.()
    },
    onBlur: () => {
      setFocused(false)
      onBlur?.()
    },
    onSelect: (event: {
      currentTarget: { selectionStart: number | null; selectionEnd: number | null }
    }) => {
      if (!onSelectionChange && !selection) return
      const next = {
        start: event.currentTarget.selectionStart ?? 0,
        end: event.currentTarget.selectionEnd ?? 0,
      }
      selection?.set(next)
      onSelectionChange?.(next)
    },
  }

  return (
    <>
      <style href="one-text-input" precedence="default">
        {PSEUDO_RULES}
      </style>
      {multiline ? (
        <textarea {...shared} rows={rows} />
      ) : (
        <input
          {...shared}
          type={type}
          onKeyDown={(event) => {
            // a single-line field submits on enter and gives up focus, as it
            // did through react-native-web.
            if (event.key !== 'Enter' || event.nativeEvent.isComposing) return
            onSubmit?.(event.currentTarget.value)
            event.currentTarget.blur()
          }}
        />
      )}
    </>
  )
}

import {
  clearTextInputListener,
  setTextInputListener,
} from '@one/runtime/core/native/text-input-events'
import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  nativeAccessibility,
  accessibilityAction,
  type NativeAccessibilityProps,
} from '@one/runtime/native/accessibility'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { tagForInstance } from '@one/runtime/native/tags'
import { nativeLayoutEvent } from '@one/runtime/native/view-host'
import {
  useNativeResponder,
  type ResponderProps,
} from '@one/runtime/react-native/gesture-responder'
import { DEFAULT_PARAGRAPH } from '@one/runtime/web/coreContract'
import { Text as CoreText, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef, useState } from 'react'
import TextInputState from 'react-native/Libraries/Components/TextInput/TextInputState'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { SootSimStyle, StyleProp } from '../../src/engine/types'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { ColorValue } from 'react-native'

type Payload = Record<string, unknown>

// RCTSinglelineTextInputView and RCTMultilineTextInputView props as TextInput.js passes them
type TextInputViewProps = NativeAccessibilityProps &
  ResponderProps & {
    text?: string
    placeholder?: string
    secureTextEntry?: boolean
    multiline?: boolean
    numberOfLines?: number
    allowFontScaling?: boolean
    maxFontSizeMultiplier?: number
    style?: StyleProp<SootSimStyle>
    placeholderTextColor?: ColorValue
    selectionColor?: ColorValue
    cursorColor?: ColorValue
    editable?: boolean
    onLayout?: ViewProps['onLayout']
    onContentSizeChange?: unknown
    onFocus?: unknown
    onBlur?: unknown
    onEndEditing?: unknown
    onChange?: unknown
    onSelectionChange?: unknown
    onSubmitEditing?: unknown
    onKeyPress?: unknown
    onScroll?: unknown
  }

type TextInputEventProp =
  | 'onFocus'
  | 'onBlur'
  | 'onEndEditing'
  | 'onChange'
  | 'onSelectionChange'
  | 'onSubmitEditing'
  | 'onKeyPress'
  | 'onContentSizeChange'
  | 'onScroll'

const EVENTS: Record<string, TextInputEventProp> = {
  focus: 'onFocus',
  blur: 'onBlur',
  endEditing: 'onEndEditing',
  change: 'onChange',
  selectionChange: 'onSelectionChange',
  submitEditing: 'onSubmitEditing',
  keyPress: 'onKeyPress',
  contentSizeChange: 'onContentSizeChange',
  scroll: 'onScroll',
}

declare global {
  function __peachCall(op: 'textInputRelease', node: number): void
  // a host that draws the field through its text node answers with a secure field's masked text
  function __peachCall(op: 'textInput', node: number, props: string): string | undefined
}

// the props RCTTextInputComponentView reads; handlers and style stay here
function viewProps(props: TextInputViewProps) {
  const result: Payload = {}
  for (const [key, value] of Object.entries(props)) {
    if (
      key === 'style' ||
      key === 'children' ||
      key === 'ref' ||
      key === 'forwardedRef' ||
      typeof value === 'function'
    )
      continue
    result[key] = value
  }
  result.placeholderTextColor = processColor(props.placeholderTextColor) ?? undefined
  result.selectionColor = processColor(props.selectionColor) ?? undefined
  result.cursorColor = processColor(props.cursorColor) ?? undefined
  if (
    process.env.VXRN_PLATFORM === 'android' &&
    typeof props.onContentSizeChange === 'function'
  )
    result.onContentSizeChange = true
  result.style = flattenStyleObject<SootSimStyle>(props.style)
  return JSON.stringify(result)
}

// the input is a text root holding what fabric measures (attributedStringBoxToMeasure): the
// latest native text, else the react tree's text, else the placeholder. the field draws it.
export const NativeTextInput = forwardRef<unknown, TextInputViewProps>(
  function NativeTextInput(props, forwarded) {
    const ref = useRef<PeachInstance>(null)
    const responder = useNativeResponder(props, ref)
    const [nativeText, setNativeText] = useState<string>()
    const [secureText, setSecureText] = useState<string>()
    const eventCount = useRef(0)
    const latest = useRef(props)
    useLayoutEffect(() => {
      latest.current = props
    })
    useLayoutEffect(() => {
      const node = ref.current!.node
      setTextInputListener(node, (name, payload) => {
        if (
          name === 'change' &&
          typeof payload.text === 'string' &&
          typeof payload.eventCount === 'number'
        ) {
          eventCount.current = payload.eventCount
          setNativeText(payload.text)
        }
        if (name === 'display' && typeof payload.text === 'string')
          setSecureText(payload.text)
        const eventProp = EVENTS[name]
        const handler = eventProp ? latest.current[eventProp] : undefined
        if (typeof handler === 'function')
          handler({ nativeEvent: { ...payload, target: tagForInstance(ref.current!) } })
      })
      const call =
        (name: string) =>
        (...args: unknown[]) =>
          __peachCall('textInputCommand', node, name, JSON.stringify(args))
      const unregister = registerCommands(node, {
        focus: call('focus'),
        blur: call('blur'),
        setTextAndSelection: (...args: unknown[]) => {
          if (args[0] === eventCount.current && typeof args[1] === 'string')
            setNativeText(args[1])
          call('setTextAndSelection')(...args)
        },
      })
      return () => {
        if (process.env.VXRN_PLATFORM === 'android') {
          const focused = TextInputState.currentlyFocusedInput()
          if (focused && 'node' in focused && focused.node === node)
            TextInputState.blurTextInput(focused)
        }
        clearTextInputListener(node)
        unregister()
        if (process.env.VXRN_PLATFORM === 'android') __peachCall('textInputRelease', node)
      }
    }, [])
    const serialized = viewProps(props)
    useLayoutEffect(() => {
      setSecureText(
        __peachCall(
          'textInput',
          ref.current!.node,
          JSON.stringify({
            ...JSON.parse(serialized),
            _nativeTag: tagForInstance(ref.current!),
          }),
        ),
      )
    }, [serialized])
    useImperativeHandle(forwarded, () => {
      const host = nativeRef(ref.current!)
      return Object.assign(host, {
        focus() {
          if (props.editable === false || TextInputState.currentlyFocusedInput() === host)
            return
          TextInputState.focusInput(host)
          __peachCall('textInputCommand', host.node, 'focus', '[]')
        },
        blur() {
          if (TextInputState.currentlyFocusedInput() !== host) return
          TextInputState.blurInput(host)
          __peachCall('textInputCommand', host.node, 'blur', '[]')
        },
        currentProps: props,
      })
    })
    const text = nativeText ?? props.text
    const shown =
      (text && props.secureTextEntry ? (secureText ?? text) : text) ||
      props.placeholder ||
      ''
    const ownStyle =
      process.env.VXRN_PLATFORM === 'linux' || process.env.VXRN_PLATFORM === 'windows'
        ? [props.style, { color: 'transparent' }]
        : process.env.VXRN_PLATFORM === 'ios'
          ? [
              props.style,
              !props.multiline && { textAlignVertical: 'center' as const },
              !text && {
                color: props.placeholderTextColor ?? { semantic: ['placeholderText'] },
              },
            ]
          : props.style
    return (
      <CoreText
        ref={ref}
        {...responder}
        nativeField={props.editable !== false}
        accessibility={nativeAccessibility(props)}
        onAccessibilityAction={(event) =>
          accessibilityAction(props, event.action, ref.current)
        }
        rnStyle={
          props.allowFontScaling == null && props.maxFontSizeMultiplier == null
            ? ownStyle
            : [
                ownStyle,
                {
                  _allowFontScaling: props.allowFontScaling ?? undefined,
                  _maxFontSizeMultiplier: props.maxFontSizeMultiplier ?? undefined,
                },
              ]
        }
        onFrame={
          props.onLayout
            ? (event) => props.onLayout?.(nativeLayoutEvent(ref.current, event.frame))
            : undefined
        }
        paragraph={{
          ...DEFAULT_PARAGRAPH,
          numberOfLines: props.multiline ? (props.numberOfLines ?? 0) : 1,
        }}
      >
        {shown}
      </CoreText>
    )
  },
)

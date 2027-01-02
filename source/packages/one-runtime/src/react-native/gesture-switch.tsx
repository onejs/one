import { containerListeners } from '@one/runtime/ios/container-events'
import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { tagForInstance } from '@one/runtime/native/tags'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import {
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useReducer,
  useRef,
} from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { SwitchProps } from 'react-native'

declare global {
  function __peachCall(op: 'gestureSwitchSize'): { width: number; height: number }
  var peachSwitchChange: (node: string, value: boolean) => void
}
const handlers = new Map<number, { props: SwitchProps; tag: number; changed(): void }>()
const android = process.env.VXRN_PLATFORM === 'android'
globalThis.peachSwitchChange = (handle, value) => {
  const entry = handlers.get(Number(handle))
  if (!entry) return
  const { props, tag } = entry
  const event = {
    nativeEvent: { value, target: tag },
    dispatchConfig: { registrationName: 'onChange' },
    target: tag,
    currentTarget: tag,
    bubbles: false,
    cancelable: false,
    defaultPrevented: false,
    eventPhase: 0,
    isTrusted: true,
    timeStamp: Date.now(),
    type: 'change',
    persist() {},
    preventDefault() {},
    stopPropagation() {},
    isDefaultPrevented: () => false,
    isPropagationStopped: () => false,
  }
  props?.onChange?.(event)
  props?.onValueChange?.(value)
  entry.changed()
}

export const Switch = forwardRef<unknown, SwitchProps>(function Switch(props, ref) {
  const instance = useRef<PeachInstance>(null)
  const [version, changed] = useReducer((value: number) => value + 1, 0)
  const disabled =
    props.disabled ?? (android && props.accessibilityState?.disabled === true)
  const value = props.value ?? false
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    const node = instance.current?.node
    if (!node) return
    handlers.set(node, { props, tag: tagForInstance(instance.current!)!, changed })
    __peachCall(
      'gestureSwitch',
      node,
      JSON.stringify({
        value,
        disabled,
        onTint: processColor(props.trackColor?.true),
        offTint: processColor(props.trackColor?.false),
        thumbTint: processColor(props.thumbColor),
        background: processColor(props.ios_backgroundColor),
        label: props.accessibilityLabel,
        hint: props.accessibilityHint,
        identifier: props.testID,
      }),
    )
  }, [props, version, value, disabled])
  useLayoutEffect(() => {
    const node = instance.current?.node
    if (node && android) {
      containerListeners.set(node, ({ event, payload }) => {
        if (event === 'switchChange' && typeof payload.value === 'boolean')
          globalThis.peachSwitchChange(String(node), payload.value)
      })
    }
    return () => {
      if (node) {
        if (android) containerListeners.delete(node)
        handlers.delete(node)
        __peachCall('gestureRemoveSwitch', node)
      }
    }
  }, [])
  return (
    <NativeLeaf
      ref={instance}
      accessibility={nativeAccessibility(
        android
          ? {
              ...props,
              accessibilityRole: props.accessibilityRole ?? 'switch',
              accessibilityState: {
                ...props.accessibilityState,
                checked: value,
                disabled,
              },
            }
          : { accessible: false },
      )}
      rnStyle={[__peachCall('gestureSwitchSize'), props.style]}
    />
  )
})

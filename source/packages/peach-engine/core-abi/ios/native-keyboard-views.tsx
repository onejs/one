import { keyboardGestureRecord } from '@one/runtime/android/display-records'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer, type ContainerEvent } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { tagForInstance } from '@one/runtime/native/tags'
import { dispatchAnimatedEvent } from '@one/runtime/react-native/reanimated-events'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Props = ViewProps & Record<string, unknown>

function keyboardView(kind: string) {
  return forwardRef<unknown, Props>(function KeyboardView(
    { style, children, onLayout, ...props },
    ref,
  ) {
    const host = useRef<PeachInstance>(null)
    const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
    const current = useRef(props)
    const synchronization = useRef(0)
    useLayoutEffect(() => {
      current.current = props
    })
    const send = () => {
      if (process.env.VXRN_PLATFORM === 'android' && kind === 'keyboardGestureArea') {
        const {
          showOnSwipeUp,
          enableSwipeToDismiss,
          interpolator,
          pointerEvents,
          offset,
        } = current.current
        controller.current!.send(
          keyboardGestureRecord(
            Boolean(showOnSwipeUp),
            Boolean(enableSwipeToDismiss),
            interpolator === 'ios',
            pointerEvents === 'box-none',
            Number(offset ?? 0),
          ),
        )
        return
      }
      // keyboard_record.h KeyboardView
      const {
        enabled,
        textInputNativeID,
        offset,
        transparent,
        visible,
        applyWorkaroundForContentInsetHitTestBug,
      } = current.current
      controller.current!.send(
        new ContainerRecord(ContainerKind.keyboardView)
          .number(tagForInstance(host.current!) ?? 0)
          .number(synchronization.current)
          .optionalFlag(typeof enabled === 'boolean' ? enabled : undefined)
          .string(typeof textInputNativeID === 'string' ? textInputNativeID : undefined)
          .number(Number(offset ?? 0))
          .flag(transparent === true)
          .flag(visible === true)
          .flag(applyWorkaroundForContentInsetHitTestBug === true),
      )
    }
    useImperativeHandle(ref, () => nativeRef(host.current!))
    useLayoutEffect(send)
    useLayoutEffect(
      () =>
        registerCommands(host.current!.node, {
          synchronizeFocusedInputLayout() {
            synchronization.current++
            send()
          },
        }),
      [],
    )
    const onEvent = ({ event, payload }: ContainerEvent) => {
      dispatchAnimatedEvent(host.current!, event, payload)
      const handler = current.current[event]
      if (typeof handler === 'function') handler({ nativeEvent: payload })
    }
    return (
      <NativeContainer
        ref={host}
        kind={kind}
        pressKeepsFocus={kind === 'keyboardExtender' || kind === 'overKeyboard'}
        {...props}
        style={style}
        onLayout={onLayout}
        controller={controller}
        onEvent={onEvent}
      >
        {children}
      </NativeContainer>
    )
  })
}

export const nativeKeyboardViews = new Map([
  ['OneKeyboardControllerView', keyboardView('keyboardController')],
  ['OneKeyboardGestureArea', keyboardView('keyboardGestureArea')],
  ['OneKeyboardBackgroundView', keyboardView('keyboardBackground')],
  ['OneKeyboardExtender', keyboardView('keyboardExtender')],
  ['OneOverKeyboardView', keyboardView('overKeyboard')],
  ['OneClippingScrollViewDecoratorView', keyboardView('keyboardScrollDecorator')],
  ['OneKeyboardToolbarGroupView', keyboardView('keyboardToolbarGroup')],
])

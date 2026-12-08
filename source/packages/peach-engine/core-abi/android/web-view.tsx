import { webViewEvents, webViewRecord } from '@one/runtime/android/media-records'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Props = ViewProps & Record<string, unknown>

const commands = [
  'goBack',
  'goForward',
  'reload',
  'stopLoading',
  'loadUrl',
  'injectJavaScript',
  'postMessage',
  'requestFocus',
  'clearFormData',
  'clearHistory',
  'clearCache',
]

export const AndroidWebView = forwardRef<PeachInstance, Props>(
  function AndroidWebView(props, forwarded) {
    const instance = useRef<PeachInstance>(null)
    const controller = useRef<{ send(spec: object): void }>(null)
    useImperativeHandle(forwarded, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      let events = 0
      for (const [index, name] of webViewEvents.entries())
        if (typeof props[name] === 'function') events |= 1 << index
      controller.current?.send(webViewRecord(props, events))
    })
    useLayoutEffect(() => {
      const node = instance.current!.node
      return registerCommands(
        node,
        Object.fromEntries(
          commands.map((command) => [
            command,
            (...args: unknown[]) =>
              __peachCall('androidWebViewCommand', node, command, JSON.stringify(args)),
          ]),
        ),
      )
    }, [])
    return (
      <NativeContainer
        ref={instance}
        controller={controller}
        kind="androidWebView"
        style={props.style}
        pointerEvents={props.pointerEvents}
        testID={props.testID}
        onLayout={props.onLayout}
        onEvent={({ event, payload }) => {
          const handler = props[event]
          if (typeof handler === 'function')
            handler({
              nativeEvent: { ...payload, target: Number(instance.current?.node) },
              persist() {},
            })
        }}
      />
    )
  },
)

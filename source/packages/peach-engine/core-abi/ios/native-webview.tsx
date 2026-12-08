import { useWebViewHost } from '@one/runtime/ios/webview-host'
import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'

type Props = ViewProps & Record<string, unknown>
const properties = new Set([
  'source',
  'newSource',
  'javaScriptEnabled',
  'fraudulentWebsiteWarningEnabled',
  'cacheEnabled',
  'useSharedProcessPool',
  'textInteractionEnabled',
  'messagingEnabled',
  'messagingModuleName',
  'hasOnOpenWindowEvent',
  'hasOnFileDownload',
  'injectedJavaScript',
  'injectedJavaScriptBeforeContentLoaded',
  'injectedJavaScriptForMainFrameOnly',
  'injectedJavaScriptBeforeContentLoadedForMainFrameOnly',
  'allowsPictureInPictureMediaPlayback',
  'allowsInlineMediaPlayback',
  'allowsAirPlayForMediaPlayback',
  'mediaPlaybackRequiresUserAction',
  'allowsBackForwardNavigationGestures',
  'automaticallyAdjustContentInsets',
  'contentInsetAdjustmentBehavior',
  'contentInset',
  'scrollIndicatorInsets',
  'scrollEnabled',
  'showsVerticalScrollIndicator',
  'showsHorizontalScrollIndicator',
  'decelerationRate',
  'bounces',
])
const events = new Set([
  'onLoadingStart',
  'onLoadingFinish',
  'onLoadingError',
  'onLoadingProgress',
  'onHttpError',
  'onMessage',
  'onShouldStartLoadWithRequest',
  'onContentProcessDidTerminate',
  'onScroll',
])
export const NativeWebView = forwardRef<unknown, Props>(
  function NativeWebView(props, forwarded) {
    const ref = useRef<PeachInstance>(null)
    useImperativeHandle(forwarded, () => nativeRef(ref.current!))
    const serialized: Record<string, unknown> = {}
    for (const [name, value] of Object.entries(props)) {
      if (value == null || name === 'style' || name === 'onLayout' || name === 'testID')
        continue
      if (events.has(name)) {
        serialized[name] = typeof value === 'function'
        continue
      }
      if (!properties.has(name))
        throw new Error(`unsupported native WebView prop ${name}`)
      if (
        (name === 'hasOnOpenWindowEvent' || name === 'hasOnFileDownload') &&
        value !== false
      )
        throw new Error(`unsupported native WebView prop ${name}`)
      if ((name === 'cacheEnabled' || name === 'useSharedProcessPool') && value !== true)
        throw new Error(`unsupported native WebView prop ${name}`)
      if (name === 'messagingModuleName' && value !== '')
        throw new Error('unsupported native WebView messaging module')
      if (
        name === 'automaticallyAdjustContentInsets' &&
        process.env.VXRN_PLATFORM !== 'macos' &&
        value !== false
      )
        throw new Error('unsupported native WebView automatic content insets')
      serialized[name] = value
    }
    useLayoutEffect(() => {
      const node = ref.current!.node
      const commands = Object.fromEntries(
        [
          'goBack',
          'goForward',
          'reload',
          'stopLoading',
          'injectJavaScript',
          'postMessage',
          'requestFocus',
        ].map((command) => [
          command,
          (...args: unknown[]) =>
            __peachCall('webViewCommand', node, command, JSON.stringify(args)),
        ]),
      )
      return registerCommands(node, commands)
    }, [])
    useWebViewHost(ref, serialized, (event, payload) => {
      const handler = props[event]
      if (typeof handler === 'function')
        handler({
          nativeEvent: { ...payload, target: Number(ref.current!.node) },
          persist() {},
        })
    })
    return (
      <NativeLeaf
        ref={ref}
        rnStyle={props.style}
        accessibility={nativeAccessibility(props)}
        onFrame={({ frame }) => props.onLayout?.({ nativeEvent: { layout: frame } })}
      />
    )
  },
)

import { useWebViewHost } from '@one/runtime/ios/webview-host'
import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { useImperativeHandle, useRef } from 'react'
import {
  dispatchWebViewEvent,
  webViewEventOptions,
  type WebViewProps as CommonWebViewProps,
} from './webViewTypes'

export type { WebViewHandle, WebViewNavigation } from './webViewTypes'

type Insets = { top?: number; right?: number; bottom?: number; left?: number }

export type WebViewProps = CommonWebViewProps & {
  contentInset?: Insets
  scrollIndicatorInsets?: Insets
  allowsBackForwardNavigationGestures?: boolean
  scrollEnabled?: boolean
}

export function WebView({
  source,
  style,
  testID,
  ref,
  contentInset,
  scrollIndicatorInsets,
  allowsBackForwardNavigationGestures,
  scrollEnabled,
  injectedJavaScript,
  ...callbacks
}: WebViewProps) {
  const host = useRef<PeachInstance>(null)
  const configure = useWebViewHost(
    host,
    {
      source,
      contentInset,
      scrollIndicatorInsets,
      allowsBackForwardNavigationGestures,
      scrollEnabled,
      injectedJavaScript,
      ...webViewEventOptions(callbacks),
      onOpenExternalLink: true,
    },
    (event, payload) => {
      if (event === 'onOpenExternalLink') {
        if (typeof payload.url === 'string')
          void appleLinkingIOS.open(payload.url).catch(console.error)
      } else dispatchWebViewEvent(callbacks, event, payload)
    },
    true,
  )
  useImperativeHandle(ref, () => {
    const command = (name: string, args = '[]') => {
      configure()
      __peachCall('webViewCommand', host.current!.node, name, args)
    }
    return {
      goBack: () => command('goBack'),
      goForward: () => command('goForward'),
      reload: () => command('reload'),
      evaluateJavaScript: (script) =>
        command('injectJavaScript', JSON.stringify([script])),
    }
  }, [configure])
  return (
    <NativeLeaf
      ref={host}
      cssStyle={style}
      accessibility={testID ? { identifier: testID } : undefined}
    />
  )
}

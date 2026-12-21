import { useWebViewHost } from '@one/runtime/ios/webview-host'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { useImperativeHandle, useRef } from 'react'
import {
  dispatchWebViewEvent,
  nativeWebViewSource,
  postMessageScript,
  webViewEventOptions,
  type WebViewProps,
} from './webViewTypes'

// the webView host ops on ios, macos, linux and windows. ios opens a link the page may not
// navigate to in its own app; the desktops keep it in the view
export function hostWebView(openExternal?: (url: string) => void) {
  return function WebView({
    source,
    script,
    style,
    inset,
    swipeNavigation,
    id,
    ref,
    ...callbacks
  }: WebViewProps) {
    const host = useRef<PeachInstance>(null)
    const configure = useWebViewHost(
      host,
      {
        source: nativeWebViewSource(source),
        injectedJavaScript: script,
        contentInset: inset,
        scrollIndicatorInsets: inset,
        allowsBackForwardNavigationGestures: swipeNavigation,
        ...webViewEventOptions(callbacks),
        onOpenExternalLink: !!openExternal,
      },
      (event, payload) => {
        if (event === 'onOpenExternalLink') {
          if (typeof payload.url === 'string') openExternal?.(payload.url)
        } else dispatchWebViewEvent(callbacks, event, payload)
      },
      true,
    )
    useImperativeHandle(ref, () => {
      const command = (name: string, args = '[]') => {
        configure()
        __peachCall('webViewCommand', host.current!.node, name, args)
      }
      const evaluate = (code: string) =>
        command('injectJavaScript', JSON.stringify([code]))
      return {
        goBack: () => command('goBack'),
        goForward: () => command('goForward'),
        reload: () => command('reload'),
        evaluate,
        postMessage: (data) => evaluate(postMessageScript(data)),
      }
    }, [configure])
    return (
      <NativeLeaf
        ref={host}
        cssStyle={style}
        accessibility={id ? { identifier: id } : undefined}
      />
    )
  }
}

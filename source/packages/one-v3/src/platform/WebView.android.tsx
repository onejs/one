import { webViewEvents, webViewRecord } from '@one/runtime/android/media-records'
import {
  containerListeners,
  sendNativeContainer,
} from '@one/runtime/ios/container-events'
import { sameRecord } from '@one/runtime/ios/container-record'
import { PeachInstance } from '@one/runtime/web/react-client'
import { useImperativeHandle, useLayoutEffect, useRef } from 'react'
import {
  dispatchWebViewEvent,
  focusDOMInput,
  nativeWebViewSource,
  postMessageScript,
  webViewEventOptions,
  type WebViewProps,
} from './webViewTypes'

type Command = 'goBack' | 'goForward' | 'reload' | 'injectJavaScript' | 'focusInput'

declare global {
  function __peachCall(
    op: 'androidWebViewCommand',
    node: number,
    command: Command,
    args: string,
  ): void
}

export function WebView({ source, script, style, id, ref, ...callbacks }: WebViewProps) {
  const host = useRef<HTMLDivElement>(null)
  const sent = useRef<{ node: number; bytes: Uint8Array }>(null)
  const current = useRef(callbacks)
  useLayoutEffect(() => {
    current.current = callbacks
  }, [callbacks])
  useImperativeHandle(ref, () => {
    function command(name: Command, args: string[] = []) {
      if (host.current instanceof PeachInstance)
        __peachCall(
          'androidWebViewCommand',
          host.current.node,
          name,
          JSON.stringify(args),
        )
    }
    const evaluate = (code: string) => command('injectJavaScript', [code])
    return {
      goBack: () => command('goBack'),
      goForward: () => command('goForward'),
      reload: () => command('reload'),
      [focusDOMInput]: () => command('focusInput'),
      evaluate,
      postMessage: (data) => evaluate(postMessageScript(data)),
    }
  }, [])
  useLayoutEffect(() => {
    if (!(host.current instanceof PeachInstance)) return
    const { node } = host.current
    containerListeners.set(node, ({ event, payload }) =>
      dispatchWebViewEvent(current.current, event, payload),
    )
    return () => {
      containerListeners.delete(node)
    }
  }, [])
  useLayoutEffect(() => {
    if (!(host.current instanceof PeachInstance)) return
    const options = webViewEventOptions(callbacks)
    let events = 0
    for (const [index, name] of webViewEvents.entries())
      if (Reflect.get(options, name) === true) events |= 1 << index
    const spec = webViewRecord(
      { source: nativeWebViewSource(source), injectedJavaScript: script, ...options },
      events,
    ).bytes()
    const { node } = host.current
    if (sent.current?.node === node && sameRecord(spec, sent.current.bytes)) return
    sent.current = { node, bytes: spec }
    sendNativeContainer(node, 'androidWebView', spec)
  })
  return <div ref={host} style={style} id={id} />
}

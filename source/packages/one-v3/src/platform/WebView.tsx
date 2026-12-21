import { useEffect, useImperativeHandle, useRef } from 'react'
import { postMessageScript, type WebViewProps } from './webViewTypes'

const bridge =
  '<script>window.oneWebView={postMessage:d=>parent.postMessage({oneWebView:String(d)},"*")}</script>'

// a frame: script, onMessage and evaluate reach an html document, which shares this origin
export function WebView({
  source,
  script,
  style,
  testID,
  ref,
  onLoadEnd,
  onMessage,
}: WebViewProps) {
  const frame = useRef<HTMLIFrameElement>(null)
  useImperativeHandle(ref, () => {
    const page = () => frame.current!.contentWindow as (Window & typeof globalThis) | null
    const evaluate = (code: string) => void page()?.eval(code)
    return {
      goBack: () => page()?.history.back(),
      goForward: () => page()?.history.forward(),
      reload: () => page()?.location.reload(),
      evaluate,
      postMessage: (data) => evaluate(postMessageScript(data)),
    }
  }, [])
  useEffect(() => {
    if (!onMessage) return
    const receive = (event: MessageEvent) => {
      if (
        event.source === frame.current?.contentWindow &&
        typeof event.data?.oneWebView === 'string'
      )
        onMessage(event.data.oneWebView)
    }
    addEventListener('message', receive)
    return () => removeEventListener('message', receive)
  }, [onMessage])
  const document =
    typeof source === 'string'
      ? undefined
      : (source.baseUrl
          ? `<base href="${source.baseUrl.replace(/"/g, '&quot;')}">`
          : '') +
        bridge +
        source.html +
        (script ? `<script>${script.replace(/<\/script/gi, '<\\/script')}</script>` : '')
  return (
    <iframe
      ref={frame}
      src={typeof source === 'string' ? source : undefined}
      srcDoc={document}
      style={{ border: 0, ...style }}
      data-testid={testID}
      onLoad={onLoadEnd}
    />
  )
}

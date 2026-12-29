import type { CSSProperties, Ref } from 'react'

export const focusDOMInput = Symbol()

export type WebViewNavigation = {
  url: string
  title?: string
  canGoBack: boolean
  canGoForward: boolean
}

export type WebViewHandle = {
  goBack(): void
  goForward(): void
  reload(): void
  evaluate(script: string): void
  // reaches the page's window as a message event
  postMessage(data: string): void
}

type WebViewEvents = {
  onNavigate?(state: WebViewNavigation): void
  onLoadStart?(): void
  onLoadEnd?(): void
  onError?(message: string): void
  onHttpError?(statusCode: number): void
  // the page sends with window.oneWebView.postMessage(data)
  onMessage?(data: string): void
  onProcessTerminate?(): void
  // the page's scroll offset in points; ios, android, and an html source on the web
  onScroll?(offset: WebViewScroll): void
}

export type WebViewScroll = { x: number; y: number }

export type WebViewInset = {
  top?: number
  right?: number
  bottom?: number
  left?: number
}

// a page's url, or a document with the origin its relative links resolve against
export type WebViewSource = string | { html: string; baseUrl?: string }

export type WebViewProps = WebViewEvents & {
  source: WebViewSource
  // runs in every page at document end
  script?: string
  style?: CSSProperties
  // space the page scrolls under, such as a translucent header; ios
  inset?: WebViewInset
  // edge swipes go back and forward; ios and macos
  swipeNavigation?: boolean
  id?: string
  ref?: Ref<WebViewHandle>
}

export function nativeWebViewSource(source: WebViewSource) {
  return typeof source === 'string' ? { uri: source } : source
}

export function postMessageScript(data: string) {
  return `window.dispatchEvent(new MessageEvent('message',{data:${JSON.stringify(data)}}))`
}
export function webViewEventOptions(events: WebViewEvents) {
  return {
    onLoadingStart: !!(events.onLoadStart || events.onNavigate),
    onLoadingFinish: !!(events.onLoadEnd || events.onNavigate),
    onLoadingError: !!(events.onError || events.onLoadEnd),
    onHttpError: !!events.onHttpError,
    messagingEnabled: !!events.onMessage,
    onMessage: !!events.onMessage,
    onContentProcessDidTerminate: !!events.onProcessTerminate,
    onRenderProcessGone: !!events.onProcessTerminate,
    onScroll: !!events.onScroll,
  }
}

export function dispatchWebViewEvent(
  props: WebViewEvents,
  event: string,
  payload: Record<string, unknown>,
) {
  if (event === 'onLoadingStart' || event === 'onLoadingFinish') {
    if (event === 'onLoadingStart') props.onLoadStart?.()
    else props.onLoadEnd?.()
    const { url, title, canGoBack, canGoForward } = payload
    if (
      typeof url === 'string' &&
      typeof canGoBack === 'boolean' &&
      typeof canGoForward === 'boolean'
    )
      props.onNavigate?.({
        url,
        ...(typeof title === 'string' && { title }),
        canGoBack,
        canGoForward,
      })
  } else if (event === 'onLoadingError') {
    if (typeof payload.description === 'string') props.onError?.(payload.description)
    props.onLoadEnd?.()
  } else if (event === 'onHttpError') {
    if (typeof payload.statusCode === 'number') props.onHttpError?.(payload.statusCode)
  } else if (event === 'onMessage') {
    if (typeof payload.data === 'string') props.onMessage?.(payload.data)
  } else if (event === 'onScroll') {
    const offset = payload.contentOffset
    if (
      typeof offset === 'object' &&
      offset !== null &&
      'x' in offset &&
      'y' in offset &&
      typeof offset.x === 'number' &&
      typeof offset.y === 'number'
    )
      props.onScroll?.({ x: offset.x, y: offset.y })
  } else if (
    event === 'onRenderProcessGone' ||
    event === 'onContentProcessDidTerminate'
  ) {
    props.onProcessTerminate?.()
  }
}

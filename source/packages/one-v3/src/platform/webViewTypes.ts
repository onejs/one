import type { CSSProperties, Ref } from 'react'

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
  evaluateJavaScript(source: string): void
}

type WebViewEvents = {
  onNavigationStateChange?(state: WebViewNavigation): void
  onLoadStart?(): void
  onLoadEnd?(): void
  onError?(description: string): void
  onHttpError?(statusCode: number): void
  onScroll?(offset: { x: number; y: number }): void
  onMessage?(data: string): void
  onProcessTerminate?(): void
}

export type WebViewProps = WebViewEvents & {
  source: { uri: string } | { html: string; baseUrl?: string }
  style?: CSSProperties
  testID?: string
  ref?: Ref<WebViewHandle>
  injectedJavaScript?: string
}

export function webViewEventOptions(events: WebViewEvents) {
  return {
    onLoadingStart: !!(events.onLoadStart || events.onNavigationStateChange),
    onLoadingFinish: !!(events.onLoadEnd || events.onNavigationStateChange),
    onLoadingError: !!(events.onError || events.onLoadEnd),
    onHttpError: !!events.onHttpError,
    onScroll: !!events.onScroll,
    messagingEnabled: !!events.onMessage,
    onMessage: !!events.onMessage,
    onContentProcessDidTerminate: !!events.onProcessTerminate,
    onRenderProcessGone: !!events.onProcessTerminate,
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
      props.onNavigationStateChange?.({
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
  } else if (
    event === 'onRenderProcessGone' ||
    event === 'onContentProcessDidTerminate'
  ) {
    props.onProcessTerminate?.()
  } else if (event === 'onScroll') {
    const offset = payload.contentOffset
    if (
      offset &&
      typeof offset === 'object' &&
      'x' in offset &&
      'y' in offset &&
      typeof offset.x === 'number' &&
      typeof offset.y === 'number'
    )
      props.onScroll?.({ x: offset.x, y: offset.y })
  }
}

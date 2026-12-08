import { ContainerKind, ContainerRecord } from '../ios/container-record'

export function videoRecord({
  url,
  autoplay,
  contentFit,
  command,
  commandRevision,
  seekToMs,
}: {
  url?: string
  autoplay?: boolean
  contentFit?: string
  command?: string
  commandRevision?: number
  seekToMs?: number
}) {
  return new ContainerRecord(ContainerKind.androidVideo)
    .string(url)
    .flag(autoplay)
    .string(contentFit)
    .string(command)
    .number(commandRevision ?? 0)
    .number(seekToMs ?? 0)
}

export const webViewEvents = [
  'onLoadingStart',
  'onLoadingFinish',
  'onLoadingError',
  'onLoadingSubResourceError',
  'onLoadingProgress',
  'onHttpError',
  'onMessage',
  'onShouldStartLoadWithRequest',
  'onOpenWindow',
  'onRenderProcessGone',
  'onScroll',
]

const property = (source: unknown, name: string): unknown =>
  source && typeof source === 'object' ? Reflect.get(source, name) : undefined

const text = (value: unknown) => (typeof value === 'string' ? value : undefined)

function flag(value: unknown, fallback: boolean) {
  if (value === true || value === 'true') return true
  if (value === false || value === 'false') return false
  return fallback
}

export function webViewRecord(props: Readonly<Record<string, unknown>>, events: number) {
  const record = new ContainerRecord(ContainerKind.androidWebView)
    .flag(flag(props.javaScriptEnabled, true))
    .flag(flag(props.javaScriptCanOpenWindowsAutomatically, false))
    .flag(flag(props.setSupportMultipleWindows, true))
    .flag(flag(props.hasOnOpenWindowEvent, false))
    .flag(flag(props.domStorageEnabled, true))
    .flag(flag(props.cacheEnabled, true))
    .flag(flag(props.thirdPartyCookiesEnabled, true))
    .flag(flag(props.scalesPageToFit, true))
    .flag(flag(props.setBuiltInZoomControls, true))
    .flag(flag(props.setDisplayZoomControls, false))
    .flag(flag(props.mediaPlaybackRequiresUserAction, true))
    .flag(flag(props.scrollEnabled, true))
    .flag(flag(props.showsHorizontalScrollIndicator, true))
    .flag(flag(props.showsVerticalScrollIndicator, true))
    .flag(flag(props.nestedScrollEnabled, false))
    .flag(flag(props.messagingEnabled, false))
    .number(events)
    .string(text(props.userAgent))
    .string(text(props.overScrollMode))
    .string(text(props.injectedJavaScript))
    .string(text(props.injectedJavaScriptObject))
  const source = props.newSource ?? props.source
  if (!source || typeof source !== 'object') return record.flag(false)
  const headers = property(source, 'headers')
  const entries = Array.isArray(headers)
    ? headers.filter((item) => item && typeof item === 'object')
    : []
  record
    .flag(true)
    .string(text(property(source, 'html')))
    .string(text(property(source, 'baseUrl')))
    .string(text(property(source, 'uri')))
    .string(text(property(source, 'method')))
    .string(text(property(source, 'body')))
    .count(entries.length)
  for (const entry of entries)
    record.string(text(property(entry, 'name'))).string(text(property(entry, 'value')))
  return record
}

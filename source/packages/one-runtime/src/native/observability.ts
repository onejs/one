export type NetworkKind = 'fetch' | 'xhr' | 'resource'

export type NetworkEntry = {
  id: string
  // arbitrary tag set by the producer (e.g. 'web', 'native', 'worker', 'main').
  // consumers use this to filter by origin surface.
  source: string
  kind: NetworkKind
  method: string
  url: string
  displayUrl: string
  startTs: number
  durationMs: number | null
  status: number | null
  statusText: string | null
  ok: boolean
  error: string | null
  size: number | null
  type: string | null
  // the file type the requesting loader named (a Rive file load is '.riv'),
  // for responses whose url and content type do not show it.
  requestedType?: string
  // exact route source bytes loaded by the serving preview runtime, when known.
  sourcePath?: string
  sourceHash?: string
  // text previews of request + response bodies. captured only when the body
  // is small + textual (see capture/body-preview.ts). null when omitted (binary,
  // streaming, oversized, unreadable). truncated flags signal that the preview
  // is a prefix of a larger body.
  requestBody?: string | null
  requestBodyTruncated?: boolean
  responseBody?: string | null
  responseBodyTruncated?: boolean
}

export type LogLevel = 'log' | 'info' | 'warn' | 'error' | 'debug'

export type LogEntry = {
  id: string
  source: string
  level: LogLevel
  ts: number
  // stringified for transport safety — structured cloning drops functions and
  // class instances, so capture sites normalize to strings up front.
  args: string[]
  stack: string | null
  // the canvas item whose app logged it
  item?: string
}

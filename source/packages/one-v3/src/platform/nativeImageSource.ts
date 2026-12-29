import { decodeRouteSegment } from '@one/route-manifest/match'

declare global {
  var __oneServerURL: string | undefined
  function __peachCall(op: 'assetURL', name: string): string
}

function isHttpURL(value: string | undefined): value is string {
  return !!value && (value.startsWith('http://') || value.startsWith('https://'))
}

function resolveDocumentBaseURI(): string | undefined {
  if (isHttpURL(globalThis.__oneServerURL)) return globalThis.__oneServerURL
  // literal `process.env.ONE_SERVER_URL` (no optional chaining) so Bun's define inlines it
  const envUrl =
    typeof process !== 'undefined' && process.env ? process.env.ONE_SERVER_URL : undefined
  // a simulated app's document is the simulator's page, so its bundle names its server
  const bundleURL =
    typeof __peachCall === 'function' ? __peachCall('bundleURL') : undefined
  if (isHttpURL(bundleURL)) return isHttpURL(envUrl) ? envUrl : bundleURL
  if (typeof document !== 'undefined' && isHttpURL(document.baseURI))
    return document.baseURI
  return isHttpURL(envUrl) ? envUrl : undefined
}

// root paths a native release build copied from public/, keyed to their bundled asset names.
// literal `process.env.ONE_PUBLIC_ASSETS` so Bun's define inlines it
const publicAssets: Record<string, string> | null = JSON.parse(
  (typeof process !== 'undefined' && process.env
    ? process.env.ONE_PUBLIC_ASSETS
    : undefined) ?? 'null',
)

export function resolveImageURL(raw: string) {
  if (raw.startsWith('/') && !raw.startsWith('//')) {
    const asset = publicAssets?.[decodeRouteSegment(raw.replace(/[?#].*/, ''))]
    if (asset) return __peachCall('assetURL', asset)
    const base = resolveDocumentBaseURI()
    if (base) return URL.parse(raw, base)?.href ?? raw
  }
  return raw
}

// skip quoted text outside url(), including generated content that mentions a path
const CSS_URL =
  /"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|(?<![\w-])url\(\s*(?:"(\/[^"]*)"|'(\/[^']*)'|(\/[^\s()'"]*))\s*\)/gi

export function resolveStyleURLs(value: string) {
  if (!value.includes('/') || !value.includes('(')) return value
  return value.replace(CSS_URL, (token, double, single, bare) => {
    const raw = double ?? single ?? bare
    if (!raw) return token
    const url = resolveImageURL(raw)
    return url === raw ? token : 'url(' + JSON.stringify(url) + ')'
  })
}

export function nativeImageSource(source: string | { uri: string }) {
  if (typeof source === 'string') return { uri: resolveImageURL(source) }
  const uri = resolveImageURL(source.uri)
  return uri === source.uri ? source : { ...source, uri }
}

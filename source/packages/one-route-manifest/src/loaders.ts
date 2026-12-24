import type { RouteParams } from './match'

export type LoaderProps<
  Params extends object = RouteParams,
  SearchParams extends object | undefined = undefined,
> = {
  path: string
  search?: string
  params: Params
  request?: Request
  subdomain?: string
} & ([SearchParams] extends [object] ? { searchParams?: SearchParams } : {})

export interface LoaderMatch {
  routeId: string
  pathname: string
  params: RouteParams
  loaderData: unknown
}

export interface InitialRouteData {
  mode?: 'ssr' | 'ssg' | 'spa' | 'spa-shell'
  loaderProps?: LoaderProps
  loaderData?: unknown
  loaderServerData?: unknown
  matches?: readonly LoaderMatch[]
  routePreloads?: readonly string[]
  css?: readonly string[]
  cssContents?: readonly string[]
  cssInlineCount?: number
  postRenderData?: Record<string, unknown>
}

export type LoaderResult =
  | { kind: 'data'; data: unknown; layoutData?: Record<string, unknown> }
  | { kind: 'redirect'; path: string; status: number }
  | {
      kind: 'error'
      status: number
      message: string
      routeId?: string
      layoutData?: Record<string, unknown>
    }

const searchKey = '__one_search'
const loaderSuffix = /_(?:(\d+)_)?vxrn_loader\.js$|_vxrn_loader(\.native)\.json$/
const loaderDirectory = /^\/(?:_one\/)?assets\//

export function encodeReservedFilenameChars(path: string) {
  return path
    .replaceAll('=', '=3d')
    .replace(
      /[<>:"|?*]/g,
      (char) => `=${char.charCodeAt(0).toString(16).padStart(2, '0')}`,
    )
}

export function toLoaderKey(pathname: string, search: string) {
  if (!search || search === '?') return pathname
  const params = new URLSearchParams(search)
  params.sort()
  const query = params.toString()
  return query ? `${pathname}?${query}` : pathname
}

export function loaderRequestPath({
  pathname,
  search = '',
  cacheKey,
  development,
  native,
  refetch,
}: {
  pathname: string
  search?: string
  cacheKey: string
  development?: boolean
  native?: boolean
  refetch?: number
}) {
  const stem = encodeReservedFilenameChars(
    new URL(pathname, 'http://one.local').pathname.replace(/^\/|\/$/g, ''),
  )
    // escape a path's own %3D, which parseLoaderRequest would read as a proxied '='
    .replace(/%(?=3d)/gi, '=25')
    .replaceAll('_', '=5f')
    .replaceAll('/', '=2f')
  const token = refetch === undefined ? '' : `_refetch_${refetch}_`
  const suffix =
    native && !development && refetch === undefined
      ? '_vxrn_loader.native.json'
      : `_${cacheKey}_vxrn_loader.js`
  const query = new URLSearchParams()
  if (search) query.set(searchKey, search.replace(/^\?/, ''))
  if (native) query.set('platform', 'native')
  return `${development ? '/_one' : ''}/assets/${stem}${token}${suffix}${query.size ? `?${query}` : ''}`
}

export function parseLoaderRequest(url: URL) {
  if (!loaderDirectory.test(url.pathname)) return
  const suffix = loaderSuffix.exec(url.pathname)
  if (!suffix) return
  const pathname = url.pathname
    .slice(0, suffix.index)
    .replace(loaderDirectory, '/')
    .replace(/_refetch_\d+_$/, '')
    .replace(/__|_/g, (match) => (match === '__' ? '_' : '/'))
    // tolerate percent-encoded '=' from proxies or stale 307 redirects
    .replace(/(?:=|%3[dD])([0-9a-f]{2})/g, (_, hex: string) =>
      String.fromCharCode(Number.parseInt(hex, 16)),
    )
  const search = url.searchParams.get(searchKey)
  const platform = url.searchParams.get('platform')
  return {
    pathname,
    search: search ? `?${search}` : '',
    cacheKey: suffix[1],
    native:
      Boolean(suffix[2]) ||
      platform === 'native' ||
      platform === 'ios' ||
      platform === 'android',
  }
}

export function frameLoaderResult(result: LoaderResult) {
  return { __oneLoader: 1, ...result }
}

export function readLoaderResult(frame: unknown): LoaderResult {
  if (frame === undefined) return { kind: 'data', data: undefined }
  if (
    typeof frame !== 'object' ||
    frame === null ||
    !Object.hasOwn(frame, '__oneLoader') ||
    !('__oneLoader' in frame) ||
    frame.__oneLoader !== 1 ||
    !('kind' in frame)
  )
    throw new Error('Invalid One loader response')

  const layoutData =
    'layoutData' in frame &&
    typeof frame.layoutData === 'object' &&
    frame.layoutData !== null &&
    !Array.isArray(frame.layoutData)
      ? Object.fromEntries(Object.entries(frame.layoutData))
      : undefined
  if (frame.kind === 'data')
    return { kind: 'data', data: 'data' in frame ? frame.data : undefined, layoutData }
  if (
    frame.kind === 'redirect' &&
    'path' in frame &&
    typeof frame.path === 'string' &&
    'status' in frame &&
    typeof frame.status === 'number'
  )
    return { kind: 'redirect', path: frame.path, status: frame.status }
  if (
    frame.kind === 'error' &&
    'status' in frame &&
    typeof frame.status === 'number' &&
    'message' in frame &&
    typeof frame.message === 'string'
  ) {
    const routeId =
      'routeId' in frame && typeof frame.routeId === 'string' ? frame.routeId : undefined
    return {
      kind: 'error',
      status: frame.status,
      message: frame.message,
      routeId,
      layoutData,
    }
  }
  throw new Error('Invalid One loader response')
}

const loaderJSXBrandKey = 'one.loader.jsx'
export const loaderJSXBrand = Symbol.for(loaderJSXBrandKey)

export function brandLoaderJSX<T extends object>(envelope: T): T {
  return Object.defineProperty(envelope, loaderJSXBrand, { value: true })
}

// JSON for a value, with the paths of the loader JSX envelopes in it, whose brand JSON drops
function loaderJSON(value: unknown) {
  const ancestry: { key: string; value: object }[] = []
  const envelopes: string[][] = []
  const json = JSON.stringify(value, function (this: object, key, item: unknown) {
    if (!item || typeof item !== 'object') return item
    while (ancestry.length && ancestry.at(-1)?.value !== this) ancestry.pop()
    if (Object.hasOwn(item, loaderJSXBrand)) {
      envelopes.push(
        ancestry.length ? [...ancestry.slice(1).map(({ key }) => key), key] : [],
      )
    }
    ancestry.push({ key, value: item })
    return item
  })
  return { json, envelopes }
}

export function jsonExpression(value: unknown, inline = false) {
  const { json, envelopes } = loaderJSON(value)
  let code = (json ?? 'undefined').replace(/([{,])"__proto__":/g, '$1["__proto__"]:')
  if (envelopes.length) {
    code =
      '((data,paths)=>{const brand=Symbol.for(' +
      JSON.stringify(loaderJSXBrandKey) +
      ');' +
      'for(const path of paths){let node=data;for(const key of path)node=node[key];' +
      'Object.defineProperty(node,brand,{value:true})}return data})(' +
      code +
      ',' +
      JSON.stringify(envelopes) +
      ')'
  }
  return inline ? code.replaceAll('<', '\\u003c') : code
}

export function loaderModuleSource(result: LoaderResult) {
  return (
    'export function loader(){return ' + jsonExpression(frameLoaderResult(result)) + '}'
  )
}

// the JSON a static export writes beside a loader module, at the path native clients request
export function nativeLoaderFile(loaderPath: string) {
  return loaderPath.replace(/_\d+_vxrn_loader\.js$/, '_vxrn_loader.native.json')
}

// a native client reads its loader result as JSON, so it never evaluates server code
export function nativeLoaderSource(result: LoaderResult) {
  const { json, envelopes } = loaderJSON(frameLoaderResult(result))
  return `{"frame":${json},"jsx":${JSON.stringify(envelopes)}}`
}

export function readNativeLoader(text: string): unknown {
  const body: unknown = JSON.parse(text)
  if (typeof body !== 'object' || body === null)
    throw new Error('Invalid One loader response')
  const frame: unknown = Reflect.get(body, 'frame')
  const jsx: unknown = Reflect.get(body, 'jsx') ?? []
  if (!Array.isArray(jsx)) throw new Error('Invalid One loader response')
  for (const path of jsx) {
    let node: unknown = frame
    for (const key of Array.isArray(path) ? path : [])
      node =
        typeof node === 'object' && node !== null
          ? Reflect.get(node, String(key))
          : undefined
    if (typeof node !== 'object' || node === null)
      throw new Error('Invalid One loader response')
    brandLoaderJSX(node)
  }
  return frame
}

export function routeLoaderData(
  pageData: unknown,
  layouts: readonly Pick<LoaderMatch, 'routeId' | 'loaderData'>[],
  failure?: { status: number; message?: string; routeId?: string },
): LoaderResult {
  const layoutData = layouts.length
    ? Object.fromEntries(layouts.map(({ routeId, loaderData }) => [routeId, loaderData]))
    : undefined
  return failure
    ? {
        kind: 'error',
        status: failure.status,
        message: failure.message ?? `Loader request failed with status ${failure.status}`,
        routeId: failure.routeId,
        layoutData,
      }
    : { kind: 'data', data: pageData, layoutData }
}

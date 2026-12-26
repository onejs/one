import { parseRoutePattern, type PageRoute, type RouteModule } from '@one/route-manifest'
import { matchRoute, type RouteParams } from '@one/route-manifest/match'
import type { Location } from './navigation'
type Param = string | number | boolean | null | undefined
export type SearchUpdate = Record<string, Param | readonly Param[]>
export type NavigationTarget =
  | string
  | {
      pathname: string
      params?: SearchUpdate
    }
function encodePathPart(part: unknown) {
  return encodeURIComponent(String(part)).replaceAll('(', '%28').replaceAll(')', '%29')
}

function encodeParam(value: NonNullable<Param> | readonly Param[]) {
  return Array.isArray(value)
    ? value.map(encodePathPart).join('/')
    : encodePathPart(value)
}

export function layoutInstanceId(layout: RouteModule, params: RouteParams): string {
  const values = layout.segments.flatMap((segment) =>
    'name' in segment ? [params[segment.name]] : [],
  )
  return JSON.stringify([layout.file, layout.pattern, ...values])
}

export function resolveHref(href: NavigationTarget): string {
  if (typeof href === 'string' || !href.params)
    return typeof href === 'string' ? href : href.pathname

  const query = { ...href.params }
  const boundary = href.pathname.search(/[?#]/)
  const template = boundary === -1 ? href.pathname : href.pathname.slice(0, boundary)
  const tail = boundary === -1 ? '' : href.pathname.slice(boundary)
  const parts: string[] = []
  for (const part of template.split('/')) {
    const segment = part.startsWith('[') ? parseRoutePattern(part)[0] : undefined
    if (!segment || (segment.kind !== 'param' && segment.kind !== 'catchAll')) {
      parts.push(part)
      continue
    }
    const param = segment.name
    const value = Object.hasOwn(query, param) ? query[param] : undefined
    delete query[param]
    if (value == null) {
      if (segment.optional) continue
      throw new Error(`Missing parameter "${param}" for route ${href.pathname}`)
    }
    parts.push(encodeParam(value))
  }
  const pathname = parts.join('/') || '/'
  return applySearchParams(pathname + tail, query)
}

function withoutRouteGroups(pathname: string) {
  return pathname.includes('(')
    ? pathname
        .split('/')
        .filter((part) => !/^\([^/()]+\)$/.test(part))
        .join('/')
    : pathname
}

export function displayHref(href: string) {
  if (external.test(href)) return href
  const boundary = href.search(/[?#]/)
  if (boundary === 0) return href
  const path = boundary === -1 ? href : href.slice(0, boundary)
  const tail = boundary === -1 ? '' : href.slice(boundary)
  return (withoutRouteGroups(path) || '/') + tail
}

const noSearchChanges: readonly [string, unknown][] = []

export function applySearchParams(href: string, changes?: Record<string, unknown>) {
  const hashIndex = href.indexOf('#')
  const beforeHash = hashIndex === -1 ? href : href.slice(0, hashIndex)
  const hash = hashIndex === -1 ? '' : href.slice(hashIndex)
  const queryIndex = beforeHash.indexOf('?')
  const entries = changes === undefined ? noSearchChanges : Object.entries(changes)
  if (queryIndex === -1 && entries.length === 0) return href
  const path = queryIndex === -1 ? beforeHash : beforeHash.slice(0, queryIndex)
  const search = new URLSearchParams(
    queryIndex === -1 ? '' : beforeHash.slice(queryIndex),
  )
  for (const [key, value] of entries) {
    search.delete(key)
    const values: readonly unknown[] = Array.isArray(value) ? value : [value]
    for (const part of values) {
      if (part == null) continue
      const type = typeof part
      if (type !== 'string' && type !== 'number' && type !== 'boolean')
        throw new TypeError(
          `Search param "${key}" cannot be written to the URL. Pass a string, number, boolean or an array of those.`,
        )
      search.append(key, String(part))
    }
  }
  return path + (search.size ? `?${search}` : '') + hash
}

export function queryParams(search: string | URLSearchParams): RouteParams {
  const query = typeof search === 'string' ? new URLSearchParams(search) : search
  if (query.size < 2) return Object.fromEntries(query)
  const params = new Map<string, string | string[]>()
  for (const [key, value] of query) {
    const previous = params.get(key)
    if (previous === undefined) params.set(key, value)
    else if (typeof previous === 'string') params.set(key, [previous, value])
    else previous.push(value)
  }
  return Object.fromEntries(params)
}

export function getLocation(routes: readonly PageRoute[], href: string, current = '/') {
  const url = new URL(href, `http://one.local${current}`)
  const match = matchRoute(routes, url.pathname)
  const pathname = withoutRouteGroups(url.pathname).replace(/\/$/, '') || '/'
  const search = url.search
  return {
    href: url.pathname + search + url.hash,
    pathname,
    search,
    hash: url.hash,
    params: search
      ? { ...queryParams(url.searchParams), ...match?.params }
      : { ...match?.params },
    match,
  } satisfies Location
}

export function visiblePath(href: string) {
  const url = new URL(href, 'http://one.local')
  return displayHref(url.pathname + url.search + url.hash)
}

export const external = /^(?:[a-z][a-z\d+.-]*:|\/\/)/i

const executableScheme = /^(?:javascript|vbscript|data):/i

export function isSafeNavigationUrl(href: string): boolean {
  let cleaned = ''
  for (let i = 0; i < href.length; i++) {
    if (href.charCodeAt(i) > 0x20) cleaned += href[i]
  }
  return !executableScheme.test(cleaned)
}

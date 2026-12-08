import { decodeRouteSegment, type RouteParams } from '@one/route-manifest/match'
import type { PageRoute } from '@one/route-manifest'

export function resolveStaticPagePath(
  route: PageRoute,
  params: RouteParams,
  encodedParams = false,
) {
  const segments: string[] = []
  for (const segment of route.segments) {
    if (segment.kind === 'group') continue
    if (segment.kind === 'static' || segment.kind === 'notFound') {
      segments.push(segment.kind === 'static' ? segment.value : '+not-found')
      continue
    }
    const value = params[segment.name]
    if (value === undefined) {
      if (!segment.optional)
        throw new Error(`missing static param ${segment.name} in ${route.file}`)
      continue
    }
    if (Array.isArray(value) && segment.kind !== 'catchAll')
      throw new Error(`static param ${segment.name} in ${route.file} must be a string`)
    const parts = Array.isArray(value)
      ? value
      : segment.kind === 'catchAll'
        ? value.split('/').filter(Boolean)
        : [value]
    for (const part of parts) {
      segments.push(encodeURIComponent(encodedParams ? decodeRouteSegment(part) : part))
    }
  }
  return '/' + segments.join('/')
}

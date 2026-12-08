import { fileRouteEntries, type ManifestOptions, type RouteEntry } from './routeEntries'
import type { RenderMode } from './routePlatform'

export { platformSuffixes, type RenderMode, type RoutePlatform } from './routePlatform'

export type RouteSegment =
  | { kind: 'static'; value: string }
  | { kind: 'group'; value: string }
  | { kind: 'param' | 'catchAll'; name: string; optional: boolean }
  | { kind: 'notFound' }

export interface RouteModule {
  file: string
  pattern: string
  segments: readonly RouteSegment[]
  mode?: RenderMode
}

export interface PageRoute extends RouteModule {
  mode: RenderMode
  layouts: readonly RouteModule[]
  middlewares: readonly string[]
  slot?: string
  intercept?: { levels: number | 'root'; pattern: string }
}

export interface ApiRoute extends RouteModule {
  middlewares: readonly string[]
}

export interface RouteManifest {
  pages: PageRoute[]
  api: ApiRoute[]
  layouts: RouteModule[]
  middleware: string[]
  document?: string
  sitemap?: string
}

const group = /^\(([^/()]+)\)$/
const parameter = /^(?:\[\[([^\[\]]+)\]\]|\[([^\[\]]+)\])$/
const slot = /^@([A-Za-z][\w-]*)$/
const interception = /^(\(\.{1,3}\)(?:\(\.\.\))*)(.+)$/

export function parseRoutePattern(pattern: string): RouteSegment[] {
  return pattern
    .split('/')
    .filter(Boolean)
    .map((part) => {
      const groupName = group.exec(part)?.[1]
      if (groupName) return { kind: 'group', value: groupName }
      if (part === '+not-found') return { kind: 'notFound' }
      const match = parameter.exec(part)
      if (!match) return { kind: 'static', value: part }
      const name = match[1] ?? match[2]
      return name.startsWith('...')
        ? { kind: 'catchAll', name: name.slice(3), optional: Boolean(match[1]) }
        : { kind: 'param', name, optional: Boolean(match[1]) }
    })
}

const specificity: Record<RouteSegment['kind'], number> = {
  static: 3,
  param: 2,
  catchAll: 1,
  group: 0,
  notFound: 0,
}

type RouteRank = { segments: RouteSegment[]; staticCount: number; notFound: boolean }

function compareRoutes(a: RouteRank, b: RouteRank): number {
  if (a.notFound !== b.notFound) return a.notFound ? 1 : -1
  const { segments: aSegments, staticCount: aStatic } = a
  const { segments: bSegments, staticCount: bStatic } = b
  const exact =
    Number(bStatic === bSegments.length) - Number(aStatic === aSegments.length)
  if (exact) return exact
  if (aStatic !== bStatic) return bStatic - aStatic
  const shared = Math.min(aSegments.length, bSegments.length)
  for (let i = 0; i < shared; i++) {
    const order = specificity[bSegments[i].kind] - specificity[aSegments[i].kind]
    if (order) return order
    const left = aSegments[i]
    const right = bSegments[i]
    const leftOptional = 'optional' in left && left.optional
    const rightOptional = 'optional' in right && right.optional
    if (leftOptional !== rightOptional) return leftOptional ? 1 : -1
  }
  const lengthOrder = bSegments.length - aSegments.length
  if (!lengthOrder) return 0
  const longer = lengthOrder > 0 ? bSegments : aSegments
  for (let i = shared; i < longer.length; i++) {
    const segment = longer[i]
    if (segment.kind !== 'notFound' && !('optional' in segment && segment.optional))
      return lengthOrder
  }
  return -lengthOrder
}

function sortRoutes<T extends RouteModule>(routes: T[], notFoundLast = false): T[] {
  if (routes.length < 2) return routes
  const ranked = routes.map((route) => {
    const segments: RouteSegment[] = []
    let staticCount = 0
    for (const segment of route.segments) {
      if (segment.kind === 'group') continue
      segments.push(segment)
      if (segment.kind === 'static') staticCount++
    }
    const notFound = notFoundLast && route.segments.at(-1)?.kind === 'notFound'
    return { route, segments, staticCount, notFound }
  })
  ranked.sort(compareRoutes)
  return ranked.map(({ route }) => route)
}

function moduleFor(file: string, parts: readonly string[]): RouteModule {
  const pattern = `/${parts.join('/')}`
  return { file, pattern, segments: parseRoutePattern(pattern) }
}

export function createRouteManifest(
  files: readonly string[],
  options: ManifestOptions = {},
): RouteManifest {
  return compileRouteManifest(fileRouteEntries(files, options), options.defaultMode)
}

export function compileRouteManifest(
  entries: readonly RouteEntry[],
  defaultMode: RenderMode = 'ssg',
): RouteManifest {
  const layouts = new Map<string, RouteModule>()
  const middleware = new Map<string, string>()
  let document: string | undefined
  let sitemap: string | undefined
  for (const { kind, parts, file, scope, mode } of entries) {
    if (kind === 'layout') {
      const layout = moduleFor(file, parts)
      if (layouts.has(scope)) throw new Error(`Multiple layouts at ${layout.pattern}`)
      layouts.set(scope, { ...layout, ...(mode && { mode }) })
    } else if (kind === 'middleware') {
      middleware.set(scope, file)
    } else if (kind === 'document') {
      if (document) throw new Error(`Multiple documents: ${document}, ${file}`)
      document = file
    } else if (kind === 'sitemap') {
      if (sitemap) throw new Error(`Multiple sitemaps: ${sitemap}, ${file}`)
      sitemap = file
    }
  }

  const pages: PageRoute[] = []
  const api: ApiRoute[] = []
  for (const { kind, parts, file, mode, parents } of entries) {
    if (kind !== 'page' && kind !== 'api') continue
    const middlewares = parents.flatMap((path) => middleware.get(path) ?? [])
    const routeParts = [...parts]
    const slotIndex = routeParts.findIndex((part) => slot.test(part))
    const slotName = slot.exec(routeParts[slotIndex] ?? '')?.[1]
    if (slotName) routeParts.splice(slotIndex, 1)
    const from = routeParts.findIndex((part) => interception.test(part))
    const match = interception.exec(routeParts[from] ?? '')
    let intercept: PageRoute['intercept']
    if (match) {
      const levels = match[1].startsWith('(...)')
        ? 'root'
        : (match[1].match(/\(\.\.\)/g)?.length ?? 0)
      const prefix = routeParts.slice(0, from)
      routeParts[from] = match[2]
      const target = [
        ...prefix.slice(0, levels === 'root' ? 0 : Math.max(0, from - levels)),
        ...routeParts.slice(from),
      ]
      intercept = { levels, pattern: `/${target.join('/')}` }
    }
    const route = moduleFor(file, routeParts)
    if (kind === 'api') {
      api.push({ ...route, middlewares })
    } else {
      pages.push({
        ...route,
        mode: mode ?? defaultMode,
        layouts: parents.flatMap((path) => layouts.get(path) ?? []),
        middlewares,
        ...(slotName && { slot: slotName }),
        ...(intercept && { intercept }),
      })
    }
  }

  return {
    pages: sortRoutes(pages, true),
    api: sortRoutes(api),
    layouts: [...layouts.values()],
    middleware: [...new Set(middleware.values())],
    document,
    sitemap,
  }
}

export function publicPath(segments: readonly RouteSegment[]): string {
  return `/${segments
    .filter((segment) => segment.kind !== 'group')
    .map((segment) => {
      if (segment.kind === 'static') return segment.value
      if (segment.kind === 'notFound') return '+not-found'
      const value = `${segment.kind === 'catchAll' ? '...' : ''}${segment.name}`
      return segment.optional ? `[[${value}]]` : `[${value}]`
    })
    .join('/')}`
}

export function projectRouteKey(routerRoot: string, file: string) {
  const path = file.replace(/^\.\//, '')
  return routerRoot === '.' || routerRoot === '' ? '/' + path : `/${routerRoot}/${path}`
}

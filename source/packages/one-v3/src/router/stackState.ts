import { type Entry, type Location, type NavigationState } from './navigation'
import { resolveHref } from './navigationLocation'
import type { PageRoute, RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export interface StackFrame {
  key: number
  name: string
  entry: Entry
  depth: number
  chain: readonly RouteModule[]
}

const routeChains = new WeakMap<PageRoute, readonly RouteModule[]>()
const singleRouteChains = new WeakMap<RouteModule, readonly RouteModule[]>()

export function routeChain(route: PageRoute): readonly RouteModule[] {
  const cached = routeChains.get(route)
  if (cached) return cached
  const chain = [...route.layouts, route]
  routeChains.set(route, chain)
  return chain
}

export function singleRouteChain(route: RouteModule): readonly RouteModule[] {
  const cached = singleRouteChains.get(route)
  if (cached) return cached
  const chain = [route]
  singleRouteChains.set(route, chain)
  return chain
}

export function layoutDepth(chain: readonly RouteModule[], layout: RouteModule) {
  return chain.findIndex(
    (ancestor) => ancestor.file === layout.file && ancestor.pattern === layout.pattern,
  )
}

// a screen is named by its file under the layout, as in Expo Router: a nested
// index page keeps its index segment, and a child layout is named by its folder
export function screenName(layout: RouteModule | undefined, child: RouteModule) {
  const path = child.pattern.slice(
    layout && layout.pattern !== '/' ? layout.pattern.length + 1 : 1,
  )
  if (!path) return 'index'
  return /(?:^|\/)index(?:[+.][^/]*)?$/.test(child.file) ? path + '/index' : path
}

function* layoutChildren(routes: readonly PageRoute[], layout: RouteModule | undefined) {
  for (const route of routes) {
    const depth = layout ? layoutDepth(route.layouts, layout) : -1
    if (
      (layout && depth < 0) ||
      route.segments.some((segment) => segment.kind === 'notFound')
    )
      continue
    const child = route.layouts[depth + 1] ?? route
    yield { name: screenName(layout, child), child, route }
  }
}

export function layoutScreenNames(routes: readonly PageRoute[], layout: RouteModule) {
  return [...new Set(Array.from(layoutChildren(routes, layout), ({ name }) => name))]
}

export function layoutIndexScreenAliases(
  routes: readonly PageRoute[],
  layout: RouteModule,
) {
  const names = new Set<string>()
  const aliases = new Map<string, string>()
  for (const { name, child, route } of layoutChildren(routes, layout)) {
    names.add(name)
    if (child === route && name.endsWith('/index')) {
      aliases.set(name.slice(0, -'/index'.length), name)
    }
  }
  for (const name of aliases.keys()) {
    if (names.has(name)) aliases.delete(name)
  }
  return aliases
}

function sameParameter(a: RouteParams[string], b: RouteParams[string]) {
  return Array.isArray(a)
    ? Array.isArray(b) &&
        a.length === b.length &&
        a.every((value, index) => value === b[index])
    : a === b
}

export function layoutScreenAtLocation(
  layout: RouteModule,
  location: Location,
  currentParams: RouteParams,
) {
  const match = location.match
  if (!match) return
  const depth = layoutDepth(match.route.layouts, layout)
  if (depth === -1) return
  for (const segment of layout.segments) {
    if (!('name' in segment)) continue
    if (!sameParameter(currentParams[segment.name], match.params[segment.name])) return
  }
  return screenName(layout, match.route.layouts[depth + 1] ?? match.route)
}

export function layoutScreens(
  routes: readonly PageRoute[],
  layout: RouteModule | undefined,
  params: RouteParams,
) {
  const screens = new Map<string, string>()
  const depths = new Map<string, number>()
  for (const { route, child, name } of layoutChildren(routes, layout)) {
    // a screen opens on its index, else its shallowest route; the ranking puts deeper routes first
    const depth =
      route.pattern === child.pattern
        ? -1
        : route.segments.filter((segment) => segment.kind !== 'group').length
    if (depth >= (depths.get(name) ?? Infinity)) continue
    const values: RouteParams = {}
    let missing = false
    for (const segment of route.segments) {
      if (!('name' in segment)) continue
      const value = params[segment.name]
      if (value !== undefined) values[segment.name] = value
      else if (!segment.optional) missing = true
    }
    if (missing) continue
    screens.set(name, resolveHref({ pathname: route.pattern, params: values }))
    depths.set(name, depth)
  }
  return screens
}

export function fallbackScreen(
  routes: readonly PageRoute[],
  layout: RouteModule,
  denied: ReadonlyMap<string, unknown>,
  params: RouteParams,
  initial?: string,
) {
  const screens = layoutScreens(routes, layout, params)
  for (const name of denied.keys()) screens.delete(name)
  return screens.get(initial ?? 'index') ?? screens.values().next().value
}

export function layoutInstanceId(layout: RouteModule, params: RouteParams): string {
  const values = layout.segments.flatMap((segment) =>
    'name' in segment ? [params[segment.name]] : [],
  )
  return JSON.stringify([layout.file, layout.pattern, ...values])
}

export function stackFrames(
  state: NavigationState,
  layout: RouteModule,
  active: Entry,
  screenKey?: number,
): StackFrame[] {
  const frames: StackFrame[] = []
  const currentParams = active.location.match?.params ?? {}
  const selfLayout = layoutInstanceId(layout, currentParams)
  const limit = state.entries.findIndex((entry) => entry.key === active.key)
  const first =
    screenKey === undefined
      ? 0
      : state.entries.findIndex(
          (entry) =>
            entry.key === screenKey || entry.layoutKeys?.get(selfLayout) === screenKey,
        )
  const entries =
    limit === -1 ? [active] : state.entries.slice(Math.max(0, first), limit + 1)
  const keys = layout.segments.flatMap((segment) =>
    'name' in segment ? [segment.name] : [],
  )
  let previousLayout: string | undefined

  for (const entry of entries) {
    if (entry.intercept) continue
    const match = entry.location.match
    if (!match) continue
    if (keys.some((key) => !sameParameter(currentParams[key], match.params[key])))
      continue
    const parent = layoutDepth(match.route.layouts, layout)
    if (parent < 0) continue

    const chain = routeChain(match.route)
    const depth = parent + 1
    const child = chain[depth]
    const name = screenName(layout, child)
    const childLayout =
      depth < chain.length - 1 ? layoutInstanceId(child, match.params) : undefined
    const tabEntryKey = entry.tabEntryKey
    const restored =
      tabEntryKey === undefined
        ? -1
        : frames.findIndex(
            (frame) =>
              frame.key === tabEntryKey ||
              (frame.entry.tabEntryKey ?? frame.entry.key) === tabEntryKey,
          )
    if (restored >= 0) {
      const [frame] = frames.splice(restored, 1)
      frames.push({ ...frame, entry, chain })
      previousLayout = childLayout
      continue
    }
    const previous = frames.at(-1)
    if (previous && childLayout !== undefined && childLayout === previousLayout) {
      frames[frames.length - 1] = { ...previous, entry, chain }
    } else {
      const frameKey =
        childLayout !== undefined
          ? (entry.layoutKeys?.get(childLayout) ?? entry.key)
          : entry.key
      frames.push({ key: frameKey, name, entry, depth, chain })
    }
    previousLayout = childLayout
  }
  return frames
}

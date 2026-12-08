import {
  applySearchParams,
  queryParams,
  type Entry,
  type Navigation,
  type NavigationState,
} from './navigation'
import { layoutScreenNames, layoutScreens, stackFrames } from './stackState'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export interface NavigationRoute {
  key: string
  name: string
  path: string
  params: RouteParams
  state?: NavigatorState
}

export interface NavigatorState {
  key: string
  type: 'stack'
  stale: false
  index: number
  routeNames: string[]
  routes: NavigationRoute[]
}

function navigatorKey(layout?: RouteModule, frameKey?: number) {
  return layout ? `${layout.pattern}:${frameKey ?? ''}` : '/:'
}

function toNavigatorState(
  state: NavigationState,
  entry: Entry,
  layout?: RouteModule,
  frameKey?: number,
): NavigatorState {
  const frames = layout ? stackFrames(state, layout, entry, frameKey) : []
  const routes = frames.map((frame): NavigationRoute => {
    const { href, params } = frame.entry.location
    const child = frame.chain[frame.depth]
    return {
      key: String(frame.key),
      name: frame.name,
      path: href,
      params,
      state:
        frame.depth < frame.chain.length - 1
          ? toNavigatorState(state, frame.entry, child, frame.key)
          : undefined,
    }
  })
  if (!layout) {
    const limit = state.entries.indexOf(entry)
    for (const item of state.entries.slice(0, limit + 1)) {
      routes.push({
        key: String(item.key),
        name:
          (item.location.match?.route.pattern ?? item.location.pathname).slice(1) ||
          'index',
        path: item.location.href,
        params: item.location.params,
      })
    }
  }
  const routeNames = layout
    ? layoutScreenNames(state.routes, layout)
    : [...new Set(state.routes.map((route) => route.pattern.slice(1) || 'index'))]
  return {
    key: navigatorKey(layout, frameKey),
    type: 'stack',
    stale: false,
    index: Math.max(0, routes.length - 1),
    routeNames,
    routes,
  }
}

const rootStateCache = new WeakMap<NavigationState, NavigatorState>()

export function rootNavigationState(state: NavigationState) {
  const existing = rootStateCache.get(state)
  if (existing) return existing
  const entry = state.entries[state.index]
  const layout = entry.location.match?.route.layouts[0]
  const root = toNavigatorState(state, entry, layout)
  rootStateCache.set(state, root)
  return root
}

export interface NavigationAction {
  type: string
  target?: string
  source?: string
  payload?: {
    name?: string
    path?: string
    params?: RouteParams
    count?: number
    pop?: boolean
    merge?: boolean
  }
}

export function dispatchNavigation(navigation: Navigation, action: NavigationAction) {
  const state = navigation.getSnapshot()
  if (
    action.source !== undefined &&
    !state.entries.some(
      (entry, index) => index <= state.index && String(entry.key) === action.source,
    )
  )
    return
  const entry = navigation.entry()
  const chain = entry.location.match?.route.layouts ?? []
  let depth = 0
  let frameKey: number | undefined
  if (action.target) {
    let active: NavigatorState | undefined = rootNavigationState(state)
    while (active && active.key !== action.target) {
      const route: NavigationRoute | undefined = active.routes[active.index]
      frameKey = route ? Number(route.key) : undefined
      active = route?.state
      depth++
    }
    if (!active) return
  }
  const layout = chain[depth]
  if (action.type === 'GO_BACK') return navigation.back()
  if (action.type === 'POP' || action.type === 'POP_TO_TOP') {
    if (!layout) {
      return action.type === 'POP'
        ? navigation.dismiss(action.payload?.count)
        : navigation.dismissAll()
    }
    const frames = stackFrames(state, layout, entry, frameKey)
    const source =
      action.type === 'POP' && action.target && action.source
        ? frames.findIndex((frame) => String(frame.key) === action.source)
        : frames.length - 1
    const count = Math.max(0, Math.trunc(action.payload?.count ?? 1))
    const target = action.type === 'POP_TO_TOP' ? 0 : Math.max(0, source - count)
    const destination = frames[target]
    if (!destination || target >= source) return
    const historyIndex = state.entries.indexOf(destination.entry)
    if (historyIndex >= 0) return navigation.dismiss(state.index - historyIndex)
    return
  }
  if (action.type === 'SET_PARAMS') return navigation.setParams(action.payload?.params)
  if (action.type === 'REPLACE_PARAMS') {
    const { href, hash } = entry.location
    const queryless = href.split(/[?#]/, 1)[0] + hash
    return navigation.replaceCurrent(applySearchParams(queryless, action.payload?.params))
  }
  const payload = action.payload
  if (!payload || !['NAVIGATE', 'PUSH', 'REPLACE', 'JUMP_TO'].includes(action.type))
    return
  if (action.type === 'NAVIGATE' && payload.pop && payload.name && layout) {
    const previous = stackFrames(state, layout, entry, frameKey).findLast((frame) => {
      if (frame.name !== payload.name) return false
      const route = frame.chain[frame.depth]
      const match = frame.entry.location.match
      return route.segments.every((segment) => {
        if (!('name' in segment)) return true
        const desired = payload.params?.[segment.name]
        const actual = match?.params[segment.name]
        return (
          desired === undefined ||
          (Array.isArray(desired)
            ? Array.isArray(actual) &&
              actual.length === desired.length &&
              desired.every((part, index) => part === actual[index])
            : desired === actual)
        )
      })
    })
    const index = previous ? state.entries.indexOf(previous.entry) : -1
    if (index >= 0 && index < state.index) return navigation.dismiss(state.index - index)
  }
  const params = { ...entry.location.match?.params, ...payload.params }
  const href =
    payload.path ??
    (payload.name && layoutScreens(state.routes, layout, params).get(payload.name))
  if (!href) return
  const change =
    action.type === 'REPLACE'
      ? navigation.replace
      : action.type === 'PUSH'
        ? navigation.push
        : navigation.navigate
  if (payload.path) return change({ pathname: href, params: payload.params })
  const destination = navigation.resolve(href)
  const matched = destination?.match?.params ?? {}
  const search = Object.fromEntries(
    Object.entries(payload.params ?? {}).filter(([key]) => !Object.hasOwn(matched, key)),
  )
  if (action.type === 'NAVIGATE' && destination?.match) {
    const { location } = entry
    if (
      destination.match.route === location.match?.route &&
      destination.pathname === location.pathname
    ) {
      const params = payload.merge
        ? { ...queryParams(location.search), ...search }
        : search
      return navigation.replaceCurrent(applySearchParams(href + location.hash, params))
    }
  }
  return change(applySearchParams(href, search))
}

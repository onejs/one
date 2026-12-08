export type Endpoint = (request: Request) => Response | string | object | null

export function isResponse(value: unknown): value is Response {
  if (value instanceof Response) return true
  return (
    value !== null &&
    typeof value === 'object' &&
    'status' in value &&
    typeof value.status === 'number' &&
    'ok' in value &&
    typeof value.ok === 'boolean'
  )
}

interface RouteState {
  readonly routes: readonly { params?: object; state?: RouteState }[]
}

export function removeParams<T extends RouteState>(state: T, paramNames: string[]): T {
  const filter = (value: RouteState): RouteState => ({
    ...value,
    routes: value.routes.map((route) => {
      const params = route.params
      const next = route.state && filter(route.state)
      if (!params || !paramNames.some((name) => Object.hasOwn(params, name)))
        return next ? { ...route, state: next } : route
      const filtered = { ...params }
      for (const name of paramNames) Reflect.deleteProperty(filtered, name)
      return {
        ...route,
        params: filtered,
        ...(next && { state: next }),
      }
    }),
  })
  return { ...state, routes: filter(state).routes }
}

export function normalizeHref(href: string): string {
  const boundary = href.search(/[?#]/)
  const path = boundary < 0 ? href : href.slice(0, boundary)
  const suffix = boundary < 0 ? '' : href.slice(boundary)
  return normalizeRoutePattern(path) + suffix
}

export function normalizeRoutePattern(pattern: string): string {
  const path = pattern.split(/[?#]/, 1)[0]
  const absolute = path.startsWith('/') ? path : '/' + path
  return absolute.length > 1 && absolute.endsWith('/') ? absolute.slice(0, -1) : absolute
}

export function matchRoutePattern(pattern: string, pathname: string): boolean {
  const path = normalizeRoutePattern(pathname)
  const glob = normalizeRoutePattern(pattern)
  if (glob === '/*' || glob === '/**' || glob === path) return true
  const prefix = /\/\*{1,2}$/.exec(glob)
  if (prefix) {
    const base = glob.slice(0, prefix.index)
    return path === base || path.startsWith(base + '/')
  }
  if (!glob.includes('*')) return false
  const regex = glob.replace(/[.+?^${}()|[\]\\]/g, '\\$&').replace(/\*+/g, '.*')
  return new RegExp('^' + regex + '$').test(path)
}

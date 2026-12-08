import { Values, type Value } from '../platform/values'
import { useAppRuntime } from './routeContext'
import type { Navigation } from './navigation'
import type { RouteParams } from '@one/route-manifest/match'

export type RouteValues = Readonly<{
  pathname: Value<string>
  href: Value<string>
  params: Value<RouteParams>
}>

function sameParams(a: RouteParams, b: RouteParams): boolean {
  if (a === b) return true
  const keys = Object.keys(a)
  if (keys.length !== Object.keys(b).length) return false
  for (const key of keys) {
    const left = a[key]
    const right = b[key]
    if (left === right) continue
    if (
      !Array.isArray(left) ||
      !Array.isArray(right) ||
      left.length !== right.length ||
      left.some((item, index) => item !== right[index])
    )
      return false
  }
  return true
}

const routeValuesByNavigation = new WeakMap<Navigation, RouteValues>()

function getRouteValues(navigation: Navigation): RouteValues {
  const existing = routeValuesByNavigation.get(navigation)
  if (existing) return existing
  let lastLocation = navigation.entry().location
  const pathnameSource = Values.value(lastLocation.pathname)
  const hrefSource = Values.value(lastLocation.href)
  const paramsSource = Values.value<RouteParams>(lastLocation.params)
  navigation.subscribe(() => {
    const next = navigation.entry().location
    if (next === lastLocation) return
    const prevParams = lastLocation.params
    lastLocation = next
    Values.batch(() => {
      pathnameSource.set(next.pathname)
      hrefSource.set(next.href)
      if (!sameParams(prevParams, next.params)) paramsSource.set(next.params)
    })
  })
  const created: RouteValues = Object.freeze({
    pathname: Values.derive(() => pathnameSource.get()),
    href: Values.derive(() => hrefSource.get()),
    params: Values.derive(() => paramsSource.get()),
  })
  routeValuesByNavigation.set(navigation, created)
  return created
}

export function useRouteValues(): RouteValues {
  const { navigation } = useAppRuntime()
  return getRouteValues(navigation)
}

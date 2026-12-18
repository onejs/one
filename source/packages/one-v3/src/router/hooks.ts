import {
  use,
  useCallback,
  useEffect,
  useEffectEvent,
  useMemo,
  useState,
  type EffectCallback,
} from 'react'
import { Values, type Value } from '../platform/values'
import { queryParams, routeParamsWithDefaults } from './navigation'
import {
  dispatchNavigation,
  rootNavigationState,
  type NavigationAction,
  type NavigatorState,
} from './navigationState'
import {
  ActiveLocationContext,
  useActiveLocation,
  useAppRuntime,
  useIsFocused,
  useNavigationState,
  useRouteScope,
  subscribeToRootState,
} from './routeContext'
import {
  DrawerControlsContext,
  NavigatorScreensContext,
  ScreenContext,
  SplitControlsContext,
  type UseScreenResult,
} from './routeRenderContext'
import { SplitPathnameContext, SplitRouteContext } from './splitScope'
import type {
  Navigation,
  NavigationEvent,
  NavigationOptions,
  NavigationTarget,
} from './navigation'
import type { RouteType, StandardSchemaV1 } from './routeTypes'
import type {
  SearchParamsOptions,
  SearchParamsUpdateOptions,
  UseSearchParamsSchemaResult,
} from './searchParamsTypes'
import type { ScreenOptions } from './Stack'
import type { ScreenEntry } from './Stack'
import type { RouteModule } from '@one/route-manifest'
import type { LoaderProps } from '@one/route-manifest/loaders'
import type { RouteParams } from '@one/route-manifest/match'

const noScreens: ScreenEntry[] = []

export function useScreen(): UseScreenResult {
  const screen = use(ScreenContext)
  const navigator = use(NavigatorScreensContext)
  if (!screen) throw new Error('One routing requires a mounted Root')
  return {
    ...screen,
    screens: navigator?.screens ?? noScreens,
    focused: navigator?.focused,
    drawer: use(DrawerControlsContext),
    split: use(SplitControlsContext),
  }
}

export function useRouter() {
  const { navigation } = useAppRuntime()
  const split = use(SplitRouteContext)
  const scope = useRouteScope()
  const splitBack = scope?.depth === split?.depth ? split?.back : undefined
  return useMemo(
    () => ({
      push: split?.options
        ? (href: NavigationTarget, options?: NavigationOptions) =>
            navigation.push(href, split.options?.(href, options))
        : navigation.push,
      replace: split?.options
        ? (href: NavigationTarget, options?: NavigationOptions) =>
            navigation.replace(href, split.options?.(href, options))
        : navigation.replace,
      navigate: split?.options
        ? (href: NavigationTarget, options?: NavigationOptions) =>
            navigation.navigate(href, split.options?.(href, options))
        : navigation.navigate,
      back: splitBack ?? navigation.back,
      canGoBack: navigation.canGoBack,
      dismiss: navigation.dismiss,
      dismissAll: navigation.dismissAll,
      clearHistory: () => navigation.clearHistory(),
      canDismiss: navigation.canDismiss,
      setParams: navigation.setParams,
      subscribe: (listener: (state: NavigatorState) => void) =>
        subscribeToRootState(navigation, listener),
      onLoadState: navigation.onLoadState,
    }),
    [navigation, split, splitBack],
  )
}

const emptyDependencies: readonly unknown[] = []

export function useFocusEffect(effect: EffectCallback, dependencies = emptyDependencies) {
  const focused = useIsFocused()
  const run = useEffectEvent(effect)
  const [applied, setApplied] = useState(dependencies)
  if (
    applied.length !== dependencies.length ||
    applied.some((value, index) => !Object.is(value, dependencies[index]))
  )
    setApplied(dependencies)
  useEffect(() => {
    if (focused) return run()
  }, [focused, applied])
}

export function usePathname() {
  const { navigation } = useAppRuntime()
  const scope = useRouteScope()
  const splitPathname = use(SplitPathnameContext)
  if (splitPathname) return splitPathname
  if (scope) return scope.entry.location.pathname
  const active = use(ActiveLocationContext)
  return active ? active.pathname : navigation.entry().location.pathname
}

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

export function useScrollGroup(groupPath?: string) {
  const { navigation } = useAppRuntime()
  const pathname = usePathname()
  useEffect(
    () => navigation.registerScrollGroup(groupPath || pathname),
    [navigation, groupPath, pathname],
  )
}

export function useUnstableGlobalHref() {
  return useActiveLocation().href
}

export function useSegments<TSegments extends string[] = string[]>(): TSegments
export function useSegments(): string[] {
  const { navigation } = useAppRuntime()
  const scope = useRouteScope()
  const location =
    scope && scope.chain[scope.depth] === scope.entry.location.match?.route
      ? scope.entry.location
      : (use(ActiveLocationContext) ?? navigation.entry().location)
  const pattern = location.match?.route.pattern ?? location.pathname
  return useMemo(() => pattern.split('/').filter(Boolean), [pattern])
}

export function useParams<T extends object = RouteParams>(): Partial<T>
export function useParams(): RouteParams {
  const { navigation } = useAppRuntime()
  const scope = useRouteScope()
  const params = scope
    ? scope.entry.location.params
    : (use(ActiveLocationContext) ?? navigation.entry().location).params
  const defaults = scope?.paramDefaults
  return useMemo(() => routeParamsWithDefaults(params, defaults), [params, defaults])
}

export function useActiveParams<T extends object = RouteParams>(): Partial<T>
export function useActiveParams(): RouteParams {
  return useActiveLocation().params
}

export const useGlobalSearchParams = useActiveParams
export const useLocalSearchParams = useParams
export function useRootNavigationState() {
  const state = useNavigationState()
  return useMemo(() => rootNavigationState(state), [state])
}

type NavigationEventFor<Type extends string> = Extract<NavigationEvent, { type: Type }>

function isNavigationEvent<Type extends string>(
  event: NavigationEvent,
  type: Type,
): event is NavigationEventFor<Type> {
  return event.type === type
}

type NavigateRoute = {
  (
    name: string,
    params?: RouteParams,
    options?: { merge?: boolean; pop?: boolean },
  ): ReturnType<typeof dispatchNavigation>
  (
    href: NavigationTarget,
    options?: NavigationOptions,
  ): ReturnType<Navigation['navigate']>
}

function isRouteParams(options: RouteParams | NavigationOptions): options is RouteParams {
  return Object.values(options).every(
    (value) => value === undefined || typeof value === 'string' || Array.isArray(value),
  )
}

export type NavigationView = Pick<Navigation, 'canGoBack' | 'setParams'> & {
  navigate: NavigateRoute
  push: NavigateRoute
  replace: NavigateRoute
  goBack: Navigation['back']
  clearHistory(): void
  setOptions(options: ScreenOptions): void
  getState(): NavigatorState
  getId(): string | undefined
  getParent<T = NavigationView>(id?: string): T | undefined
  isFocused(): boolean
  dispatch(action: NavigationAction): void
  addListener<Type extends string>(
    event: Type,
    listener: (event: NavigationEventFor<Type>) => void,
  ): () => void
}

const noRouteChain: readonly RouteModule[] = []

function parentPath(file: string, parent: string) {
  const parts = parent.startsWith('.')
    ? file
        .replace(
          /\.(?:(?:web|ios|android|macos|linux|windows|desktop|native)\.)?[jt]sx?$/,
          '',
        )
        .replace(/\+(?:ssr|ssg|spa)(?=\/|$)/g, '')
        .split('/')
        .filter((part) => part && part !== '.')
    : []
  for (const part of parent.split('/').filter(Boolean)) {
    if (part === '..') {
      if (!parts.length)
        throw new Error(`Cannot resolve path "${parent}" relative to "${file}"`)
      parts.pop()
    } else if (part !== '.') {
      parts.push(part)
    }
  }
  if (parts.at(-1) === '_layout') parts.pop()
  return '/' + parts.join('/')
}

export function navigationView(
  navigation: Navigation,
  chain: readonly RouteModule[],
  level: number,
  localDepth: number,
  key: number | undefined,
  focused: boolean,
): NavigationView {
  function getState() {
    let state = rootNavigationState(navigation.getSnapshot())
    for (let index = 0; index < level; index++) {
      const nested = state.routes[state.index]?.state
      if (!nested) break
      state = nested
    }
    return state
  }

  function routeKey() {
    if (level === localDepth) return key ?? navigation.entry().key
    const state = getState()
    return Number(state.routes[state.index]?.key ?? navigation.entry().key)
  }

  function getParent<T = NavigationView>(id?: string): T | undefined
  function getParent(id?: string) {
    const next =
      id === undefined
        ? level - 1
        : chain.findIndex((layout, index) => index < level && layout.pattern === id)
    return next >= 0
      ? navigationView(navigation, chain, next, localDepth, key, focused)
      : undefined
  }

  function changeRoute(
    type: 'NAVIGATE' | 'PUSH' | 'REPLACE',
    change: Navigation['navigate'],
  ): NavigateRoute {
    function apply(
      name: string,
      params?: RouteParams,
      options?: { merge?: boolean; pop?: boolean },
    ): ReturnType<typeof dispatchNavigation>
    function apply(
      href: NavigationTarget,
      options?: NavigationOptions,
    ): ReturnType<Navigation['navigate']>
    function apply(
      href: NavigationTarget,
      params?: RouteParams | NavigationOptions,
      options?: { merge?: boolean; pop?: boolean },
    ) {
      if (params && !isRouteParams(params)) return change(href, params)
      if (typeof href !== 'string') return change(href)
      const { key, routeNames } = getState()
      if (routeNames.includes(href))
        return dispatchNavigation(navigation, {
          type,
          target: key,
          payload: { name: href, params, ...options },
        })
      return change(params ? { pathname: href, params } : href)
    }
    return apply
  }

  return {
    navigate: changeRoute('NAVIGATE', navigation.navigate),
    push: changeRoute('PUSH', navigation.push),
    replace: changeRoute('REPLACE', navigation.replace),
    goBack: navigation.back,
    clearHistory: () => navigation.clearHistory(chain[level]),
    canGoBack: navigation.canGoBack,
    setParams: navigation.setParams,
    setOptions: (options) =>
      navigation.setOptions(routeKey(), chain[level]?.file, options),
    getState,
    getId: () => chain[level]?.pattern,
    getParent,
    isFocused: () => focused,
    dispatch: (action) =>
      dispatchNavigation(navigation, {
        ...action,
        target: action.target ?? getState().key,
      }),
    addListener(event, listener) {
      function deliver(candidate: NavigationEvent) {
        if (isNavigationEvent(candidate, event)) listener(candidate)
      }
      if (event === 'state') return navigation.subscribe(() => deliver({ type: 'state' }))
      if (event === 'beforeRemove')
        return navigation.subscribeBeforeRemove(routeKey(), deliver)
      if (event !== 'focus' && event !== 'blur')
        return navigation.subscribeRouteEvent(routeKey(), deliver)
      const route = routeKey()
      let entry = navigation.entry().key
      return navigation.subscribe(() => {
        const current = navigation.entry().key
        if (current === entry) return
        const target = event === 'blur' ? entry : current
        entry = current
        if (key === undefined || target === route)
          deliver({
            type: event === 'blur' ? 'blur' : 'focus',
            target: String(target),
          })
      })
    },
  }
}

export function useNavigation<T = NavigationView>(parent?: string): T
export function useNavigation(parent?: string): NavigationView {
  return useScopedNavigation(parent, false)
}

export function useLayoutNavigation() {
  return useScopedNavigation(undefined, true)
}

function useScopedNavigation(
  parent: string | undefined,
  layout: boolean,
): NavigationView {
  const { navigation } = useAppRuntime()
  const scope = useRouteScope()
  const focused = useIsFocused()
  const chain = scope?.chain ?? noRouteChain
  const key = scope?.screenKey ?? scope?.entry.key
  const localDepth = Math.max(0, (scope?.depth ?? 0) - (layout ? 0 : 1))
  const path = parent && parentPath(chain[scope?.depth ?? 0]?.file ?? '/', parent)
  const depth =
    path === '/'
      ? 0
      : path
        ? chain.findIndex(
            (layout, index) => index <= localDepth && layout.pattern === path,
          )
        : localDepth
  if (depth < 0)
    throw new Error(`Could not find parent navigation with route "${parent}".`)
  return useMemo(
    () => navigationView(navigation, chain, depth, localDepth, key, focused),
    [navigation, chain, depth, key, localDepth, focused],
  )
}

export function createRoute<Path extends string = string>() {
  type Params =
    RouteType<Path> extends { Params: infer Value extends object } ? Value : RouteParams
  return {
    useParams: () => useParams<Params>(),
    useActiveParams: () => useActiveParams<Params>(),
    createLoader: <T>(loader: (props: LoaderProps<Params>) => T) => loader,
  }
}

export class SearchValidationError extends Error {
  readonly routerCode = 'VALIDATE_SEARCH'

  constructor(
    message: string,
    readonly issues: unknown[] = [],
  ) {
    super(message)
    this.name = 'SearchValidationError'
  }
}

const readOnlySearch = 'useSearchParams returns a read-only URLSearchParams object'

class ReadOnlyURLSearchParams extends URLSearchParams {
  override set(): never {
    throw new Error(readOnlySearch)
  }
  override append(): never {
    throw new Error(readOnlySearch)
  }
  override delete(): never {
    throw new Error(readOnlySearch)
  }
}

type Update = (
  update: Record<string, unknown>,
  options?: SearchParamsUpdateOptions,
) => void

export function useSearchParams(options?: SearchParamsOptions): URLSearchParams
export function useSearchParams<Schema extends StandardSchemaV1<unknown, object>>(
  schema: Schema,
  options?: SearchParamsOptions,
): UseSearchParamsSchemaResult<Schema>
export function useSearchParams(
  input?: SearchParamsOptions | StandardSchemaV1<unknown, object>,
  options?: SearchParamsOptions,
): URLSearchParams | UseSearchParamsSchemaResult<StandardSchemaV1<unknown, object>> {
  const schema = input && '~standard' in input ? input : undefined
  const global = (input && 'global' in input ? input.global : options?.global) ?? false
  const { navigation } = useAppRuntime()
  const active = useActiveLocation()
  const scope = useRouteScope()
  const { search, params } = global ? active : (scope?.entry.location ?? active)
  const defaults = global ? undefined : scope?.paramDefaults
  const scopeHref = global ? undefined : scope?.entry.location.href
  const update: Update = useCallback(
    (changes, opts) => {
      void navigation
        .updateSearch(changes, opts?.replace === true, scopeHref)
        .catch(console.error)
    },
    [navigation, scopeHref],
  )
  return useMemo(() => {
    if (!schema) {
      const entries = Object.entries(routeParamsWithDefaults(params, defaults)).flatMap<
        [string, string]
      >(([key, value]) =>
        (Array.isArray(value) ? value : [value]).map<[string, string]>((part) => [
          key,
          part,
        ]),
      )
      return new ReadOnlyURLSearchParams(entries)
    }
    const result = schema['~standard'].validate(queryParams(search))
    if ('then' in result)
      throw new TypeError('One search params require synchronous validation')
    if (result.issues) {
      const description = result.issues
        .map((issue) => {
          const path = issue.path
            ?.map((segment) =>
              String(typeof segment === 'object' ? segment.key : segment),
            )
            .join('.')
          return path ? `${path}: ${issue.message}` : issue.message
        })
        .join('; ')
      throw new SearchValidationError(`Invalid search params (${description})`, [
        ...result.issues,
      ])
    }
    return [result.value, update] as const
  }, [schema, search, params, defaults, update])
}

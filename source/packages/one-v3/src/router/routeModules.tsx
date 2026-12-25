import {
  Component,
  lazy,
  type ComponentType,
  type ErrorInfo,
  type PropsWithChildren,
  type ReactNode,
} from 'react'
import { LoaderResponseError } from './loaderStore'
import { useRenderRuntime, useRouteScope } from './routeRenderContext'
import { markRouteError, recoverRoute } from './warmSession'
import type { HydrateMode } from './earlyLinkTaps'
import type { ParamValidator, RouteValidationFn } from './validateParams'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export interface ErrorRouteInfo {
  pathname?: string
  routeName?: string
  params?: RouteParams
  errorType?: 'render' | 'loader' | 'hydration'
  componentStack?: string
}

export interface ErrorBoundaryProps {
  error: Error
  retry(): Promise<void>
  route?: ErrorRouteInfo
}

export type RouteRestore =
  | boolean
  | ((saved: {
      pathname: string
      params: RouteParams
    }) => boolean | string | null | undefined)

export interface SuspenseFallbackProps {
  route: string
  params: RouteParams
}

interface LoadedRoute {
  default?: ComponentType<PropsWithChildren>
  loader?: unknown
  validateParams?: ParamValidator
  validateRoute?: RouteValidationFn
  ErrorBoundary?: ComponentType<ErrorBoundaryProps>
  unstable_settings?: { initialRouteName?: string; [group: string]: unknown }
  restore?: RouteRestore
  hydrate?: HydrateMode
  SuspenseFallback?: ComponentType<SuspenseFallbackProps>
}

export const routeName = (file: string) =>
  file.replace(/^\.\//, '').replace(/(?:\+[^.]+)?\.[jt]sx?$/, '')

export type RouteModules = Record<
  string,
  (prefetch?: () => boolean) => LoadedRoute | Promise<LoadedRoute>
>

class RouteErrorBoundary extends Component<
  {
    fallback: ComponentType<ErrorBoundaryProps>
    file: string
    refetch(): Promise<void>
    children: ReactNode
  },
  { error?: Error; componentStack?: string }
> {
  state: { error?: Error; componentStack?: string } = {}

  static getDerivedStateFromError(error: unknown) {
    return { error: error instanceof Error ? error : new Error(String(error)) }
  }

  componentDidCatch(_error: Error, { componentStack }: ErrorInfo) {
    markRouteError()
    this.setState({ componentStack: componentStack ?? undefined })
  }

  retry = async () => {
    if (this.state.error instanceof LoaderResponseError) await this.props.refetch()
    recoverRoute()
    return new Promise<void>((resolve) => {
      this.setState({ error: undefined, componentStack: undefined }, resolve)
    })
  }

  render() {
    const { error, componentStack } = this.state
    const { fallback: Fallback, children, file } = this.props
    if (!error) return children
    return (
      <Fallback
        error={error}
        retry={this.retry}
        route={{
          routeName: routeName(file),
          errorType: error instanceof LoaderResponseError ? 'loader' : 'render',
          componentStack,
        }}
      />
    )
  }
}

function isRouteView(value: unknown): value is ComponentType {
  if (typeof value === 'function') return true
  if (typeof value !== 'object' || value === null || !('$$typeof' in value)) return false
  return (
    value.$$typeof === Symbol.for('react.memo') ||
    value.$$typeof === Symbol.for('react.forward_ref') ||
    value.$$typeof === Symbol.for('react.lazy')
  )
}

function createRouteView(file: string, module: LoadedRoute) {
  const { default: defaultView, ErrorBoundary, ...named } = module
  const View =
    defaultView ??
    Object.entries(named)
      .filter(([name]) => /^[A-Z]/.test(name) && name !== 'SuspenseFallback')
      .map(([, value]) => value)
      .find(isRouteView)
  if (!View) throw new Error(`No page component export for One route ${file}`)
  const Screen =
    typeof module.loader === 'function'
      ? function LoaderScreen() {
          const { loaders } = useRenderRuntime()
          const scope = useRouteScope()
          const error = scope && loaders.snapshot(scope.entry.location).error
          if (error instanceof LoaderResponseError && error.routeId === file) throw error
          return <View />
        }
      : View
  if (!ErrorBoundary) return Screen
  return function ScreenWithErrorBoundary() {
    const app = useRenderRuntime()
    const scope = useRouteScope()
    return (
      <RouteErrorBoundary
        fallback={ErrorBoundary}
        file={file}
        refetch={async () => {
          if (scope) await app.refetch(scope.entry.location)
        }}
      >
        <Screen />
      </RouteErrorBoundary>
    )
  }
}

type PendingRoute = { promise: Promise<LoadedRoute>; prefetch: boolean }

export class RouteModuleCache {
  #pending = new Map<string, PendingRoute>()
  #loaded = new Map<string, LoadedRoute>()
  #views = new Map<string, ComponentType>()

  readonly #modules: RouteModules

  constructor(modules: RouteModules) {
    this.#modules = modules
  }

  getLoaded(file: string): LoadedRoute | undefined {
    return this.#loaded.get(file)
  }

  getPreloaded(route: {
    file: string
    layouts: readonly RouteModule[]
  }): LoadedRoute[] | undefined {
    const loaded: LoadedRoute[] = []
    for (const layout of route.layouts) {
      const mod = this.getLoaded(layout.file)
      if (!mod) return undefined
      loaded.push(mod)
    }
    const page = this.getLoaded(route.file)
    if (!page) return undefined
    loaded.push(page)
    return loaded
  }

  load(file: string, prefetch = false): Promise<LoadedRoute> {
    const available = this.getLoaded(file)
    if (available) return Promise.resolve(available)
    const existing = this.#pending.get(file)
    if (existing) {
      // a navigation that joins a prefetch needs its page, so a failure recovers
      existing.prefetch &&= prefetch
      return existing.promise
    }
    let read: RouteModules[string] | undefined
    try {
      read = this.#modules[file]
    } catch (error) {
      return Promise.reject(error)
    }
    if (!read)
      return Promise.reject(new Error(`No module registered for One route ${file}`))
    const load = read
    const pending: PendingRoute = {
      prefetch,
      promise: Promise.resolve()
        .then(() => load(() => pending.prefetch))
        .then((module) => {
          this.#loaded.set(file, module)
          return module
        })
        .finally(() => {
          this.#pending.delete(file)
        }),
    }
    this.#pending.set(file, pending)
    return pending.promise
  }

  preload(route: { file: string; layouts: readonly RouteModule[] }, prefetch = false) {
    const pending = route.layouts.map((layout) => this.load(layout.file, prefetch))
    pending.push(this.load(route.file, prefetch))
    return Promise.all(pending)
  }

  async loadDocument(file: string) {
    const { default: Document } = await this.load(file)
    if (!Document) throw new Error('One document is missing its default export: ' + file)
    return Document
  }

  // the fallback of the nearest layout above the route at depth
  suspenseFallback(chain: readonly RouteModule[], depth: number) {
    for (let index = depth - 1; index >= 0; index--) {
      const fallback = this.#loaded.get(chain[index].file)?.SuspenseFallback
      if (fallback) return fallback
    }
  }

  view(file: string) {
    const existing = this.#views.get(file)
    if (existing) return existing
    const available = this.#loaded.get(file)
    if (available) {
      const view = createRouteView(file, available)
      this.#views.set(file, view)
      return view
    }
    const view = lazy(async () => ({
      default: createRouteView(file, await this.load(file)),
    }))
    this.#views.set(file, view)
    return view
  }
}

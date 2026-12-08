import { readLoaderResult, type LoaderProps } from '@one/route-manifest/loaders'
import {
  createContext,
  lazy,
  Suspense,
  useContext,
  useEffect,
  useState,
  type ComponentType,
  type ReactNode,
} from 'react'
import { fetchNativeLoader } from './nativeLoader'

export type { NativeAppManifest } from '@one/bundler/project-options'

export interface NativeRouteRequest {
  id: string
  route: string
  path: string
  params: string
  visible: boolean
}

export interface NativeRouteBridge {
  observe(callback: (requests: NativeRouteRequest[]) => void): () => void
  navigate(operation: string, path: string): Promise<void>
}

export interface NativeRouteModule {
  default: ComponentType
  loader?: (props: LoaderProps) => unknown
}

interface NativeRouteValue {
  path: string
  params: Record<string, string | string[]>
  data: unknown
  state: 'idle' | 'loading'
  refetch(): Promise<void>
  router: {
    push(path: string): Promise<void>
    replace(path: string): Promise<void>
    back(): Promise<void>
  }
}

const NativeRoute = createContext<NativeRouteValue | null>(null)
const SurfacePortal = lazy(() => import('./nativePortal.native'))

function useNativeRoute() {
  const route = useContext(NativeRoute)
  if (!route) throw new Error('native route hooks require a native-owned route surface')
  return route
}

export function useRouter() {
  return useNativeRoute().router
}
export function useParams() {
  return useNativeRoute().params
}
export function usePathname() {
  return useNativeRoute().path.split('?')[0]
}
export function useLoader<Loader extends (...args: never[]) => unknown>(
  loader: Loader,
): Awaited<ReturnType<Loader>>
export function useLoader(_loader: unknown): unknown {
  return useNativeRoute().data
}
export function useLoaderState<Loader extends (...args: never[]) => unknown>(
  loader: Loader,
): {
  data: Awaited<ReturnType<Loader>>
  state: 'idle' | 'loading'
  refetch(): Promise<void>
}
export function useLoaderState(_loader: unknown) {
  return useNativeRoute()
}

export function NativeRouteHost({
  app: App,
  bridge,
  modules,
  loaderURL,
}: {
  app: ComponentType
  bridge: NativeRouteBridge
  modules: Record<string, () => Promise<NativeRouteModule>>
  loaderURL(href: string): string
}) {
  return (
    <>
      <App />
      <NativeRouteSurfaces
        bridge={bridge}
        modules={modules}
        loaderURL={loaderURL}
        portal={SurfacePortal}
      />
    </>
  )
}

export function NativeRouteSurfaces({
  bridge,
  modules,
  loaderURL,
  portal: Portal,
}: {
  bridge: NativeRouteBridge
  modules: Record<string, () => Promise<NativeRouteModule>>
  loaderURL(href: string): string
  portal: ComponentType<{
    hostName: string
    name: string
    style: { flex: number; display: 'flex' | 'none' }
    children: ReactNode
  }>
}) {
  const [requests, setRequests] = useState<NativeRouteRequest[]>([])
  useEffect(() => bridge.observe(setRequests), [bridge])
  return (
    <Suspense fallback={null}>
      {requests.map((request) => (
        <Portal
          key={request.id}
          hostName={request.id}
          name=""
          style={{ flex: 1, display: request.visible ? 'flex' : 'none' }}
        >
          <NativeRoutePage
            request={request}
            bridge={bridge}
            modules={modules}
            loaderURL={loaderURL}
          />
        </Portal>
      ))}
    </Suspense>
  )
}

export function NativeRoutePage({
  request,
  bridge,
  modules,
  loaderURL,
}: {
  request: NativeRouteRequest
  bridge: Pick<NativeRouteBridge, 'navigate'>
  modules: Record<string, () => Promise<NativeRouteModule>>
  loaderURL(href: string): string
}) {
  const [loaded, setLoaded] = useState<{
    View: ComponentType
    value: NativeRouteValue
  } | null>(null)
  const [error, setError] = useState<Error | null>(null)
  useEffect(() => {
    const controller = new AbortController()
    const load = modules[request.route]
    if (!load) throw new Error(`no TypeScript module for native request ${request.route}`)
    const params: unknown = JSON.parse(request.params)
    if (!isParams(params)) throw new Error('invalid native route parameters')
    const router = {
      push: (path: string) => bridge.navigate('push', path),
      replace: (path: string) => bridge.navigate('replace', path),
      back: () => bridge.navigate('back', ''),
    }
    const read = async () => {
      const result = readLoaderResult(
        await fetchNativeLoader(loaderURL(request.path), controller.signal),
      )
      if (result.kind === 'redirect') {
        if (!controller.signal.aborted) await router.replace(result.path)
        return { redirect: true, data: undefined }
      }
      if (result.kind === 'error') throw new Error(result.message)
      return { redirect: false, data: result.data }
    }
    void load()
      .then(async (module) => {
        const initial = module.loader
          ? await read()
          : { redirect: false, data: undefined }
        if (controller.signal.aborted || initial.redirect) return
        const value: NativeRouteValue = {
          path: request.path,
          params,
          data: initial.data,
          state: 'idle',
          router,
          async refetch() {
            setLoaded(
              (current) =>
                current && { ...current, value: { ...current.value, state: 'loading' } },
            )
            const next = await read()
            if (!controller.signal.aborted && !next.redirect)
              setLoaded(
                (current) =>
                  current && {
                    ...current,
                    value: { ...current.value, data: next.data, state: 'idle' },
                  },
              )
          },
        }
        setLoaded({ View: module.default, value })
      })
      .catch((reason: unknown) => {
        if (!controller.signal.aborted)
          setError(reason instanceof Error ? reason : new Error(String(reason)))
      })
    return () => controller.abort()
  }, [request.id, bridge, modules, loaderURL])
  if (error) throw error
  if (!loaded) return null
  return (
    <NativeRoute.Provider value={loaded.value}>
      <loaded.View />
    </NativeRoute.Provider>
  )
}

function isParams(value: unknown): value is Record<string, string | string[]> {
  return (
    typeof value === 'object' &&
    value !== null &&
    !Array.isArray(value) &&
    Object.values(value).every(
      (item) =>
        typeof item === 'string' ||
        (Array.isArray(item) && item.every((part) => typeof part === 'string')),
    )
  )
}

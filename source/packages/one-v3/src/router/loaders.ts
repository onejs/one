import { useCallback, useMemo, useSyncExternalStore } from 'react'
import { reviveLoaderData, type RevivedLoaderData } from './loaderJSX'
import { LoaderResponseError, type LoaderStore } from './loaderStore'
import { useActiveLocation, useAppRuntime, useRouteScope } from './routeContext'
import type { Location } from './navigation'
import type { LoaderMatch } from '@one/route-manifest/loaders'

type Loader = (...args: never[]) => unknown
type Refetch = { refetch(): Promise<void>; state: 'idle' | 'loading' }

function useLoaderSnapshot(loaders: LoaderStore, location: Location) {
  const snapshot = useCallback(() => loaders.snapshot(location), [loaders, location])
  const subscribe = useCallback(
    (listener: () => void) => {
      const release = loaders.retain(location)
      const unsubscribe = loaders.subscribe(listener)
      return () => {
        unsubscribe()
        release()
      }
    },
    [loaders, location],
  )
  return useSyncExternalStore(subscribe, snapshot, snapshot)
}

export function useLoaderState<T extends Loader>(
  loader: T,
): Refetch & {
  data: RevivedLoaderData<Awaited<ReturnType<T>>>
}
export function useLoaderState(): Refetch
export function useLoaderState(_loader?: Loader): Refetch & { data: unknown } {
  const { loaders, refetch } = useAppRuntime()
  const scope = useRouteScope()
  const active = useActiveLocation()
  const location = scope?.entry.location ?? active
  const state = useLoaderSnapshot(loaders, location)
  const routeId = scope?.chain[scope.depth].file
  const { error } = state
  if (
    error &&
    (!(error instanceof LoaderResponseError) || !routeId || error.routeId === routeId)
  )
    throw error
  const match = routeId
    ? state.matches.find((match) => match.routeId === routeId)
    : state.matches.at(-1)
  return {
    data: reviveLoaderData(match?.loaderData),
    state: state.state,
    refetch: () => refetch(location),
  }
}

export function useLoader<T extends Loader>(
  loader: T,
): RevivedLoaderData<Awaited<ReturnType<T>>> {
  return useLoaderState(loader).data
}

export { refetchLoader } from './routeRoot'

export function useMatches(): LoaderMatch[] {
  const { loaders } = useAppRuntime()
  const location = useActiveLocation()
  const { matches } = useLoaderSnapshot(loaders, location)
  return useMemo(() => {
    const revived = matches.map((match) => {
      const loaderData = reviveLoaderData(match.loaderData)
      return Object.is(loaderData, match.loaderData) ? match : { ...match, loaderData }
    })
    return revived
  }, [matches])
}

export function useMatch(routeId: string) {
  return useMatches().find((match) => match.routeId === routeId)
}

export function usePageMatch() {
  return useMatches().at(-1)
}

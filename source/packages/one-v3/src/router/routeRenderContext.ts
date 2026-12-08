import { createContext, useContext } from 'react'
import type { Entry } from './navigation'
import type { Runtime } from './routeRoot'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export interface RouteScope {
  entry: Entry
  chain: readonly RouteModule[]
  depth: number
  screenKey?: number
  paramDefaults?: RouteParams
}

export const AppContext = createContext<Runtime | null>(null)
export const ScopeContext = createContext<RouteScope | null>(null)

export function useRenderRuntime() {
  const app = useContext(AppContext)
  if (!app) throw new Error('One routing requires a mounted Root')
  return app
}

export function useRouteScope() {
  return useContext(ScopeContext)
}

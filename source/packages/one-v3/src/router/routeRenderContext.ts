import { createContext, useContext } from 'react'
import type { Entry } from './navigation'
import type { Runtime } from './routeRoot'
import type { ColumnVisibility } from './Split'
import type { ScreenEntry } from './Stack'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

export interface RouteScope {
  entry: Entry
  chain: readonly RouteModule[]
  depth: number
  screenKey?: number
  paramDefaults?: RouteParams
}

export type ScreenInfo = Pick<
  ScreenEntry,
  'key' | 'name' | 'href' | 'params' | 'isFocused' | 'options'
>

export interface ScreenSet {
  screens: ScreenEntry[]
  focused: ScreenEntry
}

export interface DrawerControls {
  isOpen: boolean
  open(): void
  close(): void
  toggle(): void
}

export interface SplitControls {
  collapsed: boolean
  columnVisibility: ColumnVisibility
  setColumnVisibility(visibility: ColumnVisibility): void
  toggleSidebar(): void
}

export interface UseScreenResult extends ScreenInfo {
  // the nearest navigator's screens; empty outside a navigator
  screens: ScreenEntry[]
  focused: ScreenEntry | undefined
  drawer: DrawerControls | undefined
  split: SplitControls | undefined
}

export const AppContext = createContext<Runtime | null>(null)
export const ScopeContext = createContext<RouteScope | null>(null)
export const ScreenContext = createContext<ScreenInfo | null>(null)
export const NavigatorScreensContext = createContext<ScreenSet | undefined>(undefined)
// the nearest Drawer and Split, which a nested Stack or Tabs does not hide
export const DrawerControlsContext = createContext<DrawerControls | undefined>(undefined)
export const SplitControlsContext = createContext<SplitControls | undefined>(undefined)

export function useRenderRuntime() {
  const app = useContext(AppContext)
  if (!app) throw new Error('One routing requires a mounted Root')
  return app
}

export function useRouteScope() {
  return useContext(ScopeContext)
}

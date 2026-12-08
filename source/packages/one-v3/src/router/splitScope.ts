import { createContext } from 'react'
import type { NavigationOptions, NavigationTarget } from './navigation'

export const splitRoot = Symbol('split root')

export type SplitNavigationOptions = NavigationOptions & { [splitRoot]?: string }

export type SplitRouteBinding = {
  depth: number
  detail?: boolean
  options?(
    href: NavigationTarget,
    options?: NavigationOptions,
  ): SplitNavigationOptions | undefined
  back?(): void
}

export const SplitRouteContext = createContext<SplitRouteBinding | null>(null)
// kept separate from SplitRouteContext so detail route changes only re-render sidebar
// components that explicitly call usePathname(), not every useRouter() or Link caller.
export const SplitPathnameContext = createContext<string | undefined>(undefined)

import { nativeRouteHref, type OneLinkingConfig } from '../router/nativeLinks'
import { mountWebApp } from '../router/webApp'
import type { RouteModules } from '../router/routeModules'
import type { WebAppFlags } from '@one/bundler/project-options'
import type { RouteManifest } from '@one/route-manifest'

export { Root } from '../router/routeContext'

export interface CreateHeadlessAppProps {
  routes: Record<string, () => Promise<unknown>>
  routerRoot: string
  manifest?: RouteManifest
  path?: string
  flags?: WebAppFlags
  linking?: OneLinkingConfig
  getSetupPromise?: () => Promise<unknown>
}

export function createApp({
  path,
  linking,
  flags,
  routes,
  routerRoot,
  manifest,
  getSetupPromise,
}: CreateHeadlessAppProps) {
  const sources: RouteModules = {}
  for (const [file, load] of Object.entries(routes)) {
    sources[file] = async () => {
      const module = await load()
      if (typeof module !== 'object' || module === null) {
        throw new TypeError('Invalid One route module: ' + file)
      }
      return module
    }
  }
  const href = path && linking && nativeRouteHref(path, linking)
  return mountWebApp(
    { routes: sources, routerRoot, manifest, flags, getSetupPromise },
    { path: href || path },
  )
}

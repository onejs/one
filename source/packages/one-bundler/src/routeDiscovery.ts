import { publicPath } from '@one/route-manifest'
import { routeBuildKey } from './webServerContract'
import type { OneProjectOptions } from './projectOptions'
import type { WebClientAssets } from './types'
import type { WebServerBuild } from './webServerContract'
import type { ProjectRoutes } from '@one/route-manifest/project'

export function createRouteDiscovery(options: {
  projectRoutes: ProjectRoutes
  oneOptions: OneProjectOptions
  development: boolean
  cacheKey: string
  client?: WebClientAssets
}) {
  if (!/^\d+$/.test(options.cacheKey))
    throw new Error('One loader cache keys must contain only digits')
  const envMode = process.env.ONE_DEFAULT_RENDER_MODE
  const defaultMode =
    envMode === 'ssg' || envMode === 'ssr' || envMode === 'spa'
      ? envMode
      : (options.oneOptions.web?.defaultRenderMode ??
        (options.oneOptions.web?.renderer === 'canvas' ? 'spa' : undefined))
  return function discover() {
    const { manifest, commands, rootMiddleware } = options.projectRoutes.scan({
      platform: 'web',
      defaultMode,
      ignored: options.oneOptions.router?.ignoredRouteFiles,
    })
    const renderPaths = [
      ...new Set([
        ...manifest.pages.map(({ file }) => file),
        ...manifest.layouts.map(({ file }) => file),
        ...(manifest.document ? [manifest.document] : []),
      ]),
    ]
    const routeToBuildInfo: WebServerBuild['routeToBuildInfo'] = {}
    for (const route of manifest.pages) {
      if (options.development && route.mode === 'ssg') route.mode = 'ssr'
      const client = options.client
      const key = routeBuildKey(route)
      const documentCss = client?.routeDocumentCss?.[key]
      const modules = [
        ...(manifest.document ? [manifest.document] : []),
        ...route.layouts.map(({ file }) => file),
        route.file,
      ]
      routeToBuildInfo[key] = {
        cleanPath: publicPath(route.segments),
        preloads: client
          ? (client.routePreloads?.[key] ?? [
              client.entry,
              ...(client.entryPreloads ?? []),
            ])
          : [],
        css: documentCss
          ? [documentCss]
          : [
              ...new Set([
                ...(client?.css ?? []),
                ...modules.flatMap((file) => client?.routeCss?.[file] ?? []),
              ]),
            ],
      }
    }
    const info: WebServerBuild = {
      constants: { CACHE_KEY: options.cacheKey },
      manifest,
      rootMiddleware,
      redirects: options.oneOptions.web?.redirects,
      routeToBuildInfo,
      routeMap: {},
      bootstrapPreloads: options.client?.bootstrapPreloads,
      cssContentsByPath: options.client?.cssContentsByPath,
      preloads: {},
      cssPreloads: {},
      loaders: {},
    }
    return { renderPaths, info, commands }
  }
}

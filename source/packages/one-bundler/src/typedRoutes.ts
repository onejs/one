import { readFile, writeFile } from 'node:fs/promises'
import { dirname, join, relative, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { appMetaDeclaration } from '@one/route-manifest/declarations'
import { injectRouteHelpers } from './injectRouteHelpers'
import { runOxcInBackground } from './oxcWorker'
import { typedRouteDeclarations } from './typedRouteDeclarations'
import type { SearchSchemaScan } from './searchParamSchemas'
import type { RouteManifest, RoutePlatform } from '@one/route-manifest'
import type { ProjectRoutes } from '@one/route-manifest/project'

const allPlatforms = [
  'web',
  'ios',
  'android',
  'macos',
  'linux',
  'windows',
] satisfies RoutePlatform[]

type Options = {
  root: string
  projectRoutes: ProjectRoutes
  platform?: RoutePlatform
  router?: {
    ignoredRouteFiles?: readonly string[]
    experimental?: { typedRoutesGeneration?: false | 'type' | 'runtime' }
  }
  app?: { meta?: object }
  onFiles?: (files: ReadonlySet<string>) => void
}

function createTypedRoutes(options: Options, watch = false) {
  const { directory: appDir } = options.projectRoutes
  const output = join(appDir, 'routes.d.ts')
  const appMetaTypes = () => {
    let config = posixSeparators(
      relative(dirname(output), join(options.root, 'one.config')),
    )
    if (!config.startsWith('.')) config = './' + config
    return appMetaDeclaration(config)
  }
  const mode = options.router?.experimental?.typedRoutesGeneration
  let dependencies = new Set<string>()
  let manifests: RouteManifest[] | undefined
  let rediscover = true
  let changedFiles = new Set<string>()
  let searchScans = new Map<string, SearchSchemaScan>()
  const warned = new Set<string>()
  let closed = false

  async function refresh() {
    if (closed || (!rediscover && !changedFiles.size)) return
    const changed = [...changedFiles]
    changedFiles = new Set()
    const fullScan = rediscover || !manifests
    if (rediscover || !manifests) {
      const targetPlatforms = options.platform ? [options.platform] : allPlatforms
      manifests = targetPlatforms.map(
        (platform) =>
          options.projectRoutes.scan({
            ignored: options.router?.ignoredRouteFiles,
            platform,
            native: platform !== 'web',
          }).manifest,
      )
      searchScans.clear()
      rediscover = false
    }
    const pages = manifests.flatMap((manifest) => manifest.pages)
    const layouts = manifests.flatMap((manifest) => manifest.layouts)
    const args: Parameters<typeof typedRouteDeclarations> = [
      options.root,
      output,
      { pages, layouts },
      changed,
      searchScans,
    ]
    const { text, files, scans, unassociated } =
      watch && fullScan
        ? await runOxcInBackground({ operation: 'routes', args })
        : typedRouteDeclarations(...args)
    if (closed) return
    searchScans = scans
    for (const location of unassociated) {
      if (warned.has(location)) continue
      warned.add(location)
      console.warn(
        `[one] ${location}: export or import the schema passed to useSearchParams so links can be typed`,
      )
    }
    const declarations = options.app?.meta ? text + appMetaTypes() : text
    const current = await readFile(output, 'utf8').catch((error: unknown) => {
      if (
        typeof error !== 'object' ||
        error === null ||
        !('code' in error) ||
        error.code !== 'ENOENT'
      )
        throw error
    })
    if (closed) return
    if (current !== declarations) await writeFile(output, declarations)
    if (mode) {
      const routes = new Map(pages.map((route) => [route.file, route]))
      for (const route of routes.values()) {
        if (closed) return
        if (
          route.slot ||
          !/\.[jt]sx?$/.test(route.file) ||
          !route.segments.some(
            (segment) => segment.kind === 'param' || segment.kind === 'catchAll',
          )
        )
          continue
        await injectRouteHelpers(
          resolve(appDir, route.file),
          route.pattern,
          mode === 'type' ? 'type' : 'runtime',
        )
      }
    }
    if (closed) return
    dependencies = files
    options.onFiles?.(dependencies)
  }
  return {
    output,
    refresh,
    change(path?: string) {
      if (path === undefined) rediscover = true
      else changedFiles.add(path)
    },
    dependsOn(path: string) {
      return dependencies.has(path)
    },
    invalidate() {
      rediscover = true
    },
    close() {
      closed = true
    },
  }
}

export async function writeTypedRoutes(options: Options) {
  await createTypedRoutes(options).refresh()
}

export function watchTypedRoutes(options: Options) {
  const types = createTypedRoutes(options, true)
  let timer: ReturnType<typeof setTimeout> | undefined
  let work = Promise.resolve()
  let closed = false

  function schedule(path?: string) {
    types.change(path)
    clearTimeout(timer)
    timer = setTimeout(() => {
      work = work.then(types.refresh).catch((error: unknown) => {
        types.invalidate()
        if (!closed) console.error('[one] route type generation failed', error)
      })
    }, 100)
  }

  schedule()
  return {
    output: types.output,
    changed(path: string, replaced: boolean) {
      if (types.dependsOn(path)) schedule(replaced ? undefined : path)
    },
    schedule,
    close() {
      clearTimeout(timer)
      closed = true
      types.close()
    },
  }
}

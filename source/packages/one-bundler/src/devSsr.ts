import { realpathSync, statSync, watch } from 'node:fs'
import { mkdir, mkdtemp, unlink, writeFile } from 'node:fs/promises'
import { pathToFileURL } from 'node:url'
import { projectRouteKey } from '@one/route-manifest'
import { matchRoute } from '@one/route-manifest/match'
import { plugin } from 'bun'
import { createBunPlugin } from './bun'
import { isBunEmbedded } from './bunProcess'
import { createDevSsrBuild } from './devSsrBuild'
import { environmentAliases } from './environmentAliases'
import { environmentGuard } from './environmentGuard'
import { decodeAssetPath } from './fileAssets'
import { createFileChanges, createTreeChanges } from './fileChanges'
import { removeRetrying, watchFolder } from './hostFiles'
import {
  basename,
  dirname,
  isAbsolute,
  join,
  leavesFolder,
  modulePath,
  relative,
  resolve,
} from './hostPaths'
import { imageData } from './imageData'
import { importMetaGlob } from './importMetaGlob'
import { loaderClient } from './loaderClient'
import { loaderSearchSchemas } from './loaderSearchSchemas'
import { createModuleGraph, trackModuleGraph } from './moduleGraph'
import { createModuleResolver } from './moduleResolver'
import { postcssPlugin } from './postcss'
import { rawResource } from './rawResource'
import { createRouteDiscovery } from './routeDiscovery'
import { createServerFileUrls } from './serverFileUrls'
import { sourceInspector } from './sourceInspector'
import { mapSpaDocuments, renderSpaDocument, spaDocumentPath } from './spaDocument'
import { watchTypedRoutes } from './typedRoutes'
import { createUrlResource } from './urlResource'
import { userBunPlugins } from './userBunPlugins'
import { webAliases } from './webAliases'
import { createWebBackground } from './webBackground'
import { createServerCss } from './webCss'
import { resolveWebRenderer } from './webEntry'
import { webEnvironment } from './webEnvironment'
import { webPlatform } from './webPlatform'
import { createWebServer } from './webServer'
import type { OneLinkingConfig } from '../../one-v3/src/router/nativeLinks'
import type { OneProjectOptions, WebAppFlags } from './projectOptions'
import type { CompilerPlugin, WebClientAssets } from './types'
import type { ReadStaticHtml, WebServerModules, WorkerContext } from './webServerContract'
import type { PageRoute } from '@one/route-manifest'
import type { ProjectRoutes } from '@one/route-manifest/project'

// one's loader URL decoder recognizes numeric cache keys
export const developmentCacheKey = '0'

type ServerFactory = typeof import('../../one-v3/src/router/web').createServerApp
type ServerGraph = {
  createServerApp: ServerFactory
  modules: WebServerModules
  getSetupPromise?: () => Promise<unknown>
}

function hotRoutePattern(route: PageRoute) {
  const parts = route.segments.map((segment) => {
    switch (segment.kind) {
      case 'static':
        return '/' + segment.value.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
      case 'group':
        return `(?:/\\(${segment.value.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}\\))?`
      case 'param':
        return segment.optional ? '(?:/[^/]+)?' : '/[^/]+'
      case 'catchAll':
        return segment.optional ? '(?:/.+)?' : '/.+'
      case 'notFound':
        return '(?:/.*)?'
    }
  })
  return '^' + parts.join('') + '/?$'
}

// the server bundle keeps ssr externals as runtime imports; a .wasm one of those
// reaches is a compiled module there, as the deployed worker receives it
plugin({
  name: 'one:server-wasm',
  setup(builder) {
    builder.onLoad({ filter: /\.wasm$/ }, ({ path }) => ({
      contents: `import{readFileSync}from'node:fs';export default new WebAssembly.Module(readFileSync(${JSON.stringify(path)}))`,
      loader: 'js',
    }))
  },
})

export async function createDevSsr(options: {
  root: string
  projectRoutes: ProjectRoutes
  watch?: boolean
  request?: (request: Request) => Response | undefined | Promise<Response | undefined>
  oneOptions: OneProjectOptions
  client?: WebClientAssets
  flags?: WebAppFlags
  linking?: OneLinkingConfig
  environment?: Record<string, string>
  serverUrl?: string
  publicDir?: string
  plugins?: readonly CompilerPlugin[]
  renderer?: string
  beforeBuild?: () => Promise<void>
  pendingRequests: () => number
  onUpdate?: (
    affected: ReadonlySet<string>,
    routes: { refetch: string[]; reload: string[]; routeFilesChanged: boolean },
  ) => void
}) {
  const root = modulePath(realpathSync(resolve(options.root)))
  const { routerRoot } = options.projectRoutes
  const appDir = options.projectRoutes.directory
  const underRoot = (path: string) => !leavesFolder(relative(root, path))
  const appDirUnderRoot = underRoot(appDir)
  const renderer = resolveWebRenderer(root, options.renderer)
  const publicRoot = resolve(root, options.publicDir ?? 'public')
  const resources = createUrlResource(root, options.publicDir)
  const environment = webEnvironment({
    ...options,
    target: 'ssr',
    mode: 'development',
  })
  for (const [key, value] of Object.entries(environment.files)) {
    process.env[key] ??= value
  }
  const setup = options.oneOptions.setupFile
  const serverSetup = typeof setup === 'string' ? setup : setup?.server
  // a file stays watched once imported. an edit to its importer takes it out of
  // the graph until the next build, and it can be edited before then
  const watchedFiles = new Map<string, Set<string>>()
  const watchedDirectories = new Set<string>()
  // keep subscriptions through invalidation because restarting the macOS stream can drop queued events
  const watchers = new Map<string, ReturnType<typeof watchFolder>>()
  let watching = false
  const contents = createFileChanges()
  function isRoutePath(path: string) {
    const offset = relative(appDir, path)
    return !leavesFolder(offset)
  }
  const graph = createModuleGraph({
    onDependency(path, isDirectory) {
      if (isBunEmbedded(path)) return
      if (isDirectory) {
        if (watchedDirectories.has(path)) return
        watchedDirectories.add(path)
        contents.remember(path)
        if (watching) watchDirectory(path)
        return
      }
      if (!isAbsolute(path) || isRoutePath(path)) return
      const directory = dirname(path)
      let files = watchedFiles.get(directory)
      if (!files) watchedFiles.set(directory, (files = new Set()))
      if (files.has(path)) return
      files.add(path)
      contents.remember(path)
      if (watching) watchDirectory(directory)
    },
  })
  const discoverRoutes = createRouteDiscovery({
    projectRoutes: options.projectRoutes,
    oneOptions: options.oneOptions,
    development: true,
    cacheKey: developmentCacheKey,
    client: options.client,
  })
  const devtools = options.oneOptions.devtools ?? true
  const inspector =
    devtools === true || (devtools !== false && devtools.inspector !== false)
  // bun's runtime resolver fails inside a compiled one and then fails the bundle that
  // follows, so edges resolve like the client engine's
  const resolveImport =
    options.watch === false
      ? undefined
      : createModuleResolver()({
          conditionNames: [
            ...(options.oneOptions.bun?.conditions ?? []),
            'bun',
            'node',
            'import',
            'default',
          ],
          extensions: ['.tsx', '.ts', '.jsx', '.js', '.mjs', '.cjs', '.json'],
          mainFields: ['module', 'main'],
        })
  const platformFiles = webPlatform(
    root,
    options.oneOptions.config?.tsConfigPaths !== false,
  )
  const serverPlugins = [
    ...(await userBunPlugins(
      options.oneOptions.bun?.plugins,
      root,
      'bun',
      'development',
    )),
    ...(options.plugins ?? []),
    ...(inspector ? [sourceInspector(root)] : []),
    environmentAliases(root, options.oneOptions.alias),
    loaderClient(root, routerRoot, options.oneOptions.alias, platformFiles),
    createWebBackground({ root, development: true }).plugin,
    createServerCss(),
    postcssPlugin(root, 'development'),
    loaderSearchSchemas(root, routerRoot, () => discoverRoutes().info.manifest),
    environmentGuard(options.oneOptions.environmentGuards),
    imageData(root, options.publicDir ?? 'public'),
    importMetaGlob(root, options.oneOptions.config?.tsConfigPaths !== false),
    rawResource(root, options.publicDir),
    resources.plugin,
    createServerFileUrls(true).plugin,
    webAliases(renderer),
    platformFiles,
    ...environment.plugins,
  ]
  const plugins = resolveImport
    ? trackModuleGraph(serverPlugins, graph, (specifier, importer) => {
        const { path, error } = resolveImport(importer, specifier)
        if (!path) throw new Error(error ?? `${specifier} is ignored in ${importer}`)
        return path
      })
    : serverPlugins
  const scratch = join(root, '.one')
  await mkdir(scratch, { recursive: true })
  const outdir = await mkdtemp(join(scratch, 'dev-ssr-'))
  const serverEntry = 'one-virtual:one-server-entry'
  graph.record(serverEntry, renderer)
  const setupPath = serverSetup ? resolve(root, serverSetup) : undefined
  if (setupPath) graph.record(serverEntry, setupPath)
  globalThis.requestAnimationFrame ??= setTimeout
  // generations share output paths and the compiler’s input maps.
  let building = Promise.resolve()
  const emitted = new Set<string>()

  function releaseModules(keep?: Set<string>) {
    // bun also registers dynamic imports in require.cache. reuse unchanged chunks.
    for (const key of Object.keys(require.cache)) {
      const path = modulePath(key)
      if (path.startsWith(outdir + '/') && !keep?.has(path)) delete require.cache[key]
    }
  }

  function discover() {
    const { renderPaths, info } = discoverRoutes()
    const hasSpaDocuments = options.client ? mapSpaDocuments(info) : false
    const manifest = info.manifest
    const apiPaths = manifest.api.map(({ file }) => file)
    const middlewarePaths = manifest.middleware
    const importFile = (path: string) => `()=>import(${JSON.stringify(path)})`
    const imports = (files: readonly string[]) =>
      files
        .map((path) => `${JSON.stringify(path)}:${importFile(resolve(appDir, path))}`)
        .join(',')
    const source = `export {createServerApp} from ${JSON.stringify(renderer)};
export const getSetupPromise=${setupPath ? importFile(setupPath) : 'undefined'};
export const modules={pages:{${imports(renderPaths)}},api:{${imports(apiPaths)}},middlewares:{${imports(middlewarePaths)}}};`
    const generatedEntry: CompilerPlugin = {
      name: 'one:dev-server-entry',
      resolve(specifier) {
        if (specifier === 'virtual:one-server-entry')
          return { kind: 'virtual', id: 'one-server-entry' }
      },
      load: {
        filter: /^one-server-entry$/,
        run() {
          return { contents: source, loader: 'js' }
        },
      },
    }
    const host = createBunPlugin([generatedEntry, ...plugins], {
      name: 'ssr',
      consumer: 'server',
      mode: 'development',
      platform: 'web',
    })
    const compiler = createDevSsrBuild(host)
    async function bundle(): Promise<ServerGraph> {
      await options.beforeBuild?.()
      const outputs = await compiler.build({
        entrypoints: ['virtual:one-server-entry'],
        outdir,
        naming: { entry: 'entry-[hash].mjs', chunk: 'chunk-[hash].mjs' },
        target: 'bun',
        format: 'esm',
        splitting: true,
        sourcemap: 'linked',
        env: 'disable',
        conditions: options.oneOptions.bun?.conditions,
        define: { __DEV__: 'true', ...environment.define },
        external: [...(options.oneOptions.ssr?.external ?? [])],
      })
      const keep = new Set(outputs.map((output) => modulePath(output.path)))
      for (const path of keep) {
        if (dirname(path) === outdir) emitted.add(path)
      }
      const entry = outputs.find((output) => output.kind === 'entry-point')
      if (!entry) throw new Error('One development server bundle did not emit an entry')
      await Promise.all(
        outputs
          .filter((output) => output.kind === 'sourcemap')
          .map(async (output) => {
            const map = host.mapOutput(await Bun.file(output.path).json(), output.path)
            await writeFile(output.path, JSON.stringify(map))
          }),
      )
      releaseModules(keep)
      const server = await import(pathToFileURL(entry.path).href)
      // an overlapping request can still lazy-load chunks from an earlier build.
      if (options.pendingRequests() === 1) {
        // a busy file stays in the set for the next build.
        await Promise.allSettled(
          [...emitted]
            .filter((path) => !keep.has(path))
            .map(async (path) => {
              await unlink(path)
              emitted.delete(path)
            }),
        )
      }
      return server
    }
    let loaded: Promise<ServerGraph> | undefined
    function serverGraph() {
      if (!loaded) {
        loaded = building.then(bundle)
        building = loaded.then(
          () => {},
          () => {},
        )
      }
      return loaded
    }
    function lazyModules<T>(
      select: (modules: WebServerModules) => Record<string, () => Promise<T>>,
      files: readonly string[],
    ) {
      return Object.fromEntries(
        files.map((path) => [
          path,
          async () => select((await serverGraph()).modules)[path](),
        ]),
      )
    }
    const pages = lazyModules((modules) => modules.pages, renderPaths)
    const routes = Object.fromEntries(
      Object.entries(pages).map(([path, entry]) => [
        projectRouteKey(routerRoot, path),
        entry,
      ]),
    )
    const api = lazyModules((modules) => modules.api, apiPaths)
    const middlewares = lazyModules((modules) => modules.middlewares, middlewarePaths)
    const modules: WebServerModules = { pages, api, middlewares }
    const getSetupPromise = setupPath
      ? async () => (await serverGraph()).getSetupPromise?.()
      : undefined
    const loadServerRenderer = async () => {
      const rendererOptions = {
        routes,
        manifest,
        routerRoot,
        flags: options.flags,
        linking: options.linking ?? options.oneOptions.router?.linking,
        getSetupPromise,
      }
      const app = await (await serverGraph()).createServerApp(rendererOptions)
      if (!app || !('render' in app))
        throw new Error('One renderer did not return a server renderer')
      return app
    }
    const handler = createWebServer(
      info,
      modules,
      loadServerRenderer,
      getSetupPromise,
      (file, dependency) => {
        graph.record(resolve(appDir, file), resolve(root, dependency))
      },
      (pathname) => {
        const path = decodeAssetPath(pathname)
        const file = path && resolve(publicRoot, `.${path}`)
        if (
          file &&
          !leavesFolder(relative(publicRoot, file)) &&
          statSync(file, { throwIfNoEntry: false })?.isFile()
        )
          return async () => new Response(Bun.file(file))
      },
    )
    return {
      handler,
      invalidate(affected: ReadonlySet<string>) {
        compiler.invalidate(affected)
        loaded = undefined
        handler.invalidate()
      },
      info,
      hasSpaDocuments,
    }
  }

  let current = discover()
  const typedRoutesId = 'one-virtual:typed-routes'
  const typedRoutes = watchTypedRoutes({
    root,
    projectRoutes: options.projectRoutes,
    router: options.oneOptions.router,
    app: options.oneOptions.app,
    onFiles(files) {
      graph.invalidate(typedRoutesId)
      for (const file of files) graph.record(typedRoutesId, file)
    },
  })
  function update(changed: readonly string[], routeFilesChanged: boolean) {
    const affected = new Set(changed.flatMap((path) => [...graph.invalidate(path)]))
    if (routeFilesChanged) current = discover()
    else current.invalidate(affected)
    const refetch: string[] = []
    const reload: string[] = []
    const rendererChanged = affected.has(serverEntry)
    if (rendererChanged) {
      graph.record(serverEntry, renderer)
      if (setupPath) graph.record(serverEntry, setupPath)
    }
    for (const route of current.info.manifest.pages) {
      if (
        rendererChanged ||
        route.layouts.some(({ file }) => affected.has(resolve(appDir, file)))
      )
        reload.push(hotRoutePattern(route))
      else if (route.file && affected.has(resolve(appDir, route.file)))
        refetch.push(hotRoutePattern(route))
    }
    options.onUpdate?.(affected, { refetch, reload, routeFilesChanged })
  }
  function handleDirectoryEvent(
    directory: string,
    event: string,
    filename: string | null,
  ) {
    if (filename) typedRoutes.changed(resolve(directory, filename), event === 'rename')
    const changed = contents.in(
      directory,
      filename,
      watchedFiles.get(directory) ?? new Set(),
    )
    if (watchedDirectories.has(directory) && contents.changed(directory))
      changed.push(directory)
    if (changed.length) update(changed, false)
  }
  function watchDirectory(directory: string) {
    if ((rootWatcher && underRoot(directory)) || watchers.has(directory)) return
    watchers.set(
      directory,
      watchFolder(directory, (event, filename) =>
        handleDirectoryEvent(directory, event, filename),
      ),
    )
  }
  // macOS can lose an edit's event altogether, so a request looks for itself
  let checkedAt = 0
  function checkWatchedFiles() {
    const changed = [
      ...[...watchedFiles.values()].flatMap((files) => [...files]),
      ...watchedDirectories,
    ].filter(contents.changed)
    checkedAt = Date.now()
    if (changed.length) update(changed, false)
  }
  function findLostChanges() {
    if (!watching || Date.now() - checkedAt < 1000) return
    checkWatchedFiles()
    onRouteEvent(null)
  }
  let routeChanges = Promise.resolve()
  const routeFileChanges =
    options.watch === false
      ? undefined
      : createTreeChanges(
          appDir,
          (path) => path !== typedRoutes.output && options.projectRoutes.watches(path),
        )
  function onRouteEvent(filename: string | null) {
    const changes = routeFileChanges?.(filename)
    if (!changes) return
    const { paths, relisted } = changes
    routeChanges = routeChanges
      .then(async () => {
        if (!watching) return
        let rediscover = relisted
        for (const path of paths)
          if (await options.projectRoutes.reload(path)) rediscover = true
        if (rediscover) typedRoutes.schedule()
        else
          for (const path of paths)
            if (/\.[cm]?[jt]sx?$/.test(path)) typedRoutes.schedule(path)
        update(paths, rediscover)
      })
      .catch((error: unknown) => console.error('[one] route update failed', error))
  }
  // on macOS, opening or closing any fs.watch restarts Bun's process-wide FSEvents stream
  // and drops events for sibling watchers, so keep one recursive watcher per root
  const rootWatcher =
    routeFileChanges && process.platform === 'darwin'
      ? watch(root, { recursive: true }, (event, filename) => {
          if (!filename) {
            checkWatchedFiles()
            if (appDirUnderRoot) onRouteEvent(null)
            return
          }
          const full = resolve(root, filename.toString())
          if (appDirUnderRoot && isRoutePath(full)) onRouteEvent(relative(appDir, full))
          const directory = dirname(full)
          if (watchedFiles.has(directory) || watchedDirectories.has(directory))
            handleDirectoryEvent(directory, event, basename(full))
          if (watchedDirectories.has(full) && contents.changed(full))
            update([full], false)
        })
      : undefined
  const routeWatcher =
    routeFileChanges && !(rootWatcher && appDirUnderRoot)
      ? watch(appDir, { recursive: true }, (_event, filename) =>
          onRouteEvent(filename?.toString() ?? null),
        )
      : undefined
  if (rootWatcher || routeWatcher) {
    watching = true
    for (const directory of watchedFiles.keys()) watchDirectory(directory)
    for (const directory of watchedDirectories) watchDirectory(directory)
  }
  const client = options.client
  let spaDocument: string | undefined
  return {
    async fetch(
      request: Request,
      env?: WorkerContext['env'],
      context?: WorkerContext['executionCtx'],
      readStaticHtml?: ReadStaticHtml,
    ) {
      const response = await options.request?.(request)
      if (response) return response
      findLostChanges()
      await routeChanges
      const readHtml =
        current.hasSpaDocuments && client
          ? async (path: string) =>
              path === spaDocumentPath
                ? new Response((spaDocument ??= renderSpaDocument(client)))
                : (readStaticHtml?.(path) ?? null)
          : readStaticHtml
      const { handler } = current
      return handler.fetch(request, env, context, readHtml)
    },
    async fetchWorker(request: Request, read: () => Promise<Response>) {
      await routeChanges
      return current.handler.fetchWorker(request, read)
    },
    urlAssets: resources.assets,
    stylesheet: environment.oneStyles.stylesheet,
    clientModules(pathname: string) {
      const { manifest } = current.info
      const route = matchRoute(
        manifest.pages.filter((route) => !route.slot && !route.intercept),
        pathname,
        { encodedParams: true },
      )?.route
      if (!route) return []
      return [
        ...(manifest.document ? [manifest.document] : []),
        ...route.layouts.map(({ file }) => file),
        route.file,
      ].map((file) => resolve(appDir, file))
    },
    async close() {
      watching = false
      typedRoutes.close()
      rootWatcher?.close()
      routeWatcher?.close()
      await routeChanges
      for (const watcher of watchers.values()) watcher.close()
      watchers.clear()
      await building
      releaseModules()
      await removeRetrying(outdir, { recursive: true, force: true })
    },
  }
}

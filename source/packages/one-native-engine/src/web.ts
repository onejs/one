import { realpathSync } from 'node:fs'
import { bunExecutable } from '@one/bundler/bun-process'
import { clientTreeShake } from '@one/bundler/client-tree-shake'
import { createDevSsr, developmentCacheKey } from '@one/bundler/dev-ssr'
import { environmentAliases } from '@one/bundler/environment-aliases'
import { environmentGuard } from '@one/bundler/environment-guard'
import { decodeAssetPath } from '@one/bundler/file-assets'
import { leavesFolder } from '@one/bundler/host-paths'
import { join, modulePath, relative, resolve } from '@one/bundler/host-paths'
import { imageData } from '@one/bundler/image-data'
import { importMetaGlob } from '@one/bundler/import-meta-glob'
import { loaderClient } from '@one/bundler/loader-client'
import { postcssPlugin } from '@one/bundler/postcss'
import {
  loadOneOptions,
  loadProjectRoutes,
  webRendering,
} from '@one/bundler/project-options'
import { rawResource } from '@one/bundler/raw-resource'
import { resolveEditorFilePath, sourceInspector } from '@one/bundler/source-inspector'
import { createUrlResource } from '@one/bundler/url-resource'
import { userBunPlugins } from '@one/bundler/user-bun-plugins'
import { webAliases } from '@one/bundler/web-aliases'
import { createWebBackground } from '@one/bundler/web-background'
import { createWebCss } from '@one/bundler/web-css'
import { createWebEntry } from '@one/bundler/web-entry'
import { webEnvironment } from '@one/bundler/web-environment'
import { webPlatform } from '@one/bundler/web-platform'
import { file, serve, type ServerWebSocket } from 'bun'
import { webSsrCssPath } from './client'
import { createWebDevtools } from './devtools'
import { createWebDevEngine } from './engine'
import { FEEDBACK_PATH, receiveFeedback } from './feedbackInbox'
import { parseJsonObject } from './json'
import {
  deferredRoutePath,
  isNativeDevRequest,
  isSameOriginDevRequest,
  nativeDevStatus,
  serveDeferredRoute,
  type NativeSocketData,
} from './nativeDevRequest'
import { openEditor } from './openEditor'
import type { NativeDevRoutes } from './server'
import type { NativeUpdate } from './types'
import type { CompilerPlugin } from '@one/bundler'

export async function createWebDevServer(options: {
  root: string
  routerRoot?: string
  oneOptions?: Parameters<typeof createWebEntry>[0]['oneOptions']
  flags?: Parameters<typeof createWebEntry>[0]['flags']
  cacheDir: string
  bun?: string
  host?: string
  port?: number
  watch?: boolean
  serverUrl?: string
  publicDir?: string
  clientEnvironment?: Record<string, string>
  serverEnvironment?: Record<string, string>
  clientPlugins?: readonly CompilerPlugin[]
  serverPlugins?: readonly CompilerPlugin[]
  renderer?: string
  request?: (request: Request) => Response | undefined | Promise<Response | undefined>
  documentHeaders?: HeadersInit
  // native apps and the hosted preview load from the same port; started by the first native request
  native?: {
    platform: 'ios' | 'macos' | 'android' | 'windows'
    start(serverUrl: string): Promise<NativeDevRoutes>
  }
}) {
  // bun names modules by their real path, and source locations are relative to the root
  const root = modulePath(realpathSync(resolve(options.root)))
  const oneOptions = options.oneOptions ?? (await loadOneOptions(root))
  const rendering = webRendering(oneOptions, options)
  const projectRoutes = await loadProjectRoutes(root, oneOptions, options.routerRoot)
  const { routerRoot } = projectRoutes
  const publicRoot = resolve(root, options.publicDir ?? 'public')
  const devtools = oneOptions.devtools ?? true
  const inspector =
    devtools === true || (devtools !== false && devtools.inspector !== false)
  const devtoolsScript = await createWebDevtools(root, devtools !== false)
  const css = createWebCss(root, options.publicDir)
  const resources = createUrlResource(root, options.publicDir)
  const background = createWebBackground({
    root,
    development: true,
  })
  const entry = await createWebEntry({
    root,
    projectRoutes,
    oneOptions,
    flags: options.flags,
    development: true,
    cacheKey: developmentCacheKey,
    renderer: rendering.renderer,
    registerWorker: background.register,
  })
  let signature = entry.signature()
  let engine: Awaited<ReturnType<typeof createWebDevEngine>> | undefined
  let ssr: Awaited<ReturnType<typeof createDevSsr>> | undefined
  let loadWorker: ((file: string) => Promise<Blob | undefined>) | undefined
  type SocketData =
    | { kind: 'hot'; epoch: string | null; sequence: string | null }
    | { kind: 'cursor' }
    | NativeSocketData
  let native: Promise<NativeDevRoutes> | undefined
  const clients = new Set<ServerWebSocket<SocketData>>()
  function publishEvent(event: string, data: unknown) {
    const message = JSON.stringify({ type: 'devtools-event', event, data })
    for (const client of clients) client.send(message)
  }
  function publish(update: NativeUpdate) {
    const message =
      update.type === 'update' ? { type: 'update', code: update.bundle.code } : update
    for (const client of clients) client.send(JSON.stringify(message))
  }
  const https = oneOptions.server?.https
  const tls = https && {
    key: Array.isArray(https.key)
      ? https.key.map((key) => {
          if (typeof key === 'string' || key instanceof Uint8Array) return key
          if ('export' in key && typeof key.export === 'function') {
            const pem: unknown = key.export({ type: 'pkcs8', format: 'pem' })
            if (typeof pem === 'string' || pem instanceof Uint8Array) return pem
          }
          throw new Error('One development HTTPS needs a PEM private key')
        })
      : https.key,
    cert: https.cert,
    ca: https.ca,
    passphrase: https.passphrase,
    requestCert: https.requestCert,
    rejectUnauthorized: https.rejectUnauthorized,
    ciphers: https.ciphers,
    secureOptions: https.secureOptions,
  }
  const server = serve<SocketData>({
    hostname: options.host ?? oneOptions.server?.host ?? '127.0.0.1',
    port: options.port ?? oneOptions.server?.port ?? 0,
    idleTimeout: 0,
    tls,
    async fetch(request, server): Promise<Response | undefined> {
      const custom = await options.request?.(request)
      if (custom) return custom
      const url = new URL(request.url)
      if (url.pathname === FEEDBACK_PATH) return receiveFeedback(request, root)
      if (
        options.native?.platform === 'ios' &&
        url.pathname === '/status' &&
        request.method !== 'OPTIONS'
      ) {
        const nativeApp = oneOptions.native ? oneOptions.native.app : undefined
        const displayName =
          nativeApp &&
          'displayName' in nativeApp &&
          typeof nativeApp.displayName === 'string'
            ? nativeApp.displayName
            : undefined
        const nativeName =
          nativeApp && 'name' in nativeApp && typeof nativeApp.name === 'string'
            ? nativeApp.name
            : undefined
        return nativeDevStatus(root, displayName ?? nativeName ?? oneOptions.app?.name)
      }
      if (options.native && (native || isNativeDevRequest(url))) {
        // a failed start retries on the next native request
        const routes = await (native ??= options.native
          .start(new URL(options.serverUrl ?? server.url).origin)
          .catch((error: unknown) => {
            native = undefined
            throw error
          }))
        const response = await routes.fetch(request, (data) =>
          server.upgrade(request, { data }),
        )
        if (response === 'upgraded') return
        if (response) return response
      }
      if (!engine || !ssr) return new Response('Starting', { status: 503 })
      if (url.pathname === '/@one/dev.js') {
        return new Response(devtoolsScript, {
          headers: { 'content-type': 'text/javascript', 'cache-control': 'no-store' },
        })
      }
      if (inspector && url.pathname === '/__one/open-source') {
        if (request.method !== 'POST')
          return new Response(null, { status: 405, headers: { allow: 'POST' } })
        if (!isSameOriginDevRequest(request)) return new Response(null, { status: 403 })
        const source = url.searchParams.get('source')
        const match = source?.match(/^(.*):(\d+):(\d+)$/)
        if (!match) return new Response('Missing source parameter', { status: 400 })
        const editor = typeof devtools === 'object' ? devtools.editor : undefined
        openEditor(
          `${resolveEditorFilePath(match[1], root)}:${match[2]}:${match[3]}`,
          editor,
        )
        return new Response('OK')
      }
      const cssAsset = css.assets.get(url.pathname)
      if (cssAsset) return new Response(cssAsset)
      if (url.pathname.startsWith(background.prefix)) {
        const file = url.pathname.slice(background.prefix.length)
        if (!background.workers.has(file)) return new Response(null, { status: 404 })
        return ssr.fetchWorker(request, async () => {
          const worker = await loadWorker?.(file)
          return worker
            ? new Response(worker, { headers: { 'cache-control': 'no-store' } })
            : new Response(null, { status: 404 })
        })
      }
      const urlAsset =
        resources.assets.get(url.pathname) ?? ssr.urlAssets.get(url.pathname)
      if (urlAsset) return new Response(urlAsset)
      if (url.pathname === webSsrCssPath) {
        await engine.waitForUpdates()
        const ids = await engine.moduleIds()
        const text = [
          ...ids.flatMap((id) => css.styles.get(id) ?? []),
          ssr.stylesheet(),
        ].join('\n')
        return new Response(text, {
          headers: { 'content-type': 'text/css', 'cache-control': 'no-store' },
        })
      }
      if (url.pathname === '/__one/hot') {
        if (!isSameOriginDevRequest(request)) return new Response(null, { status: 403 })
        if (
          server.upgrade(request, {
            data: {
              kind: 'hot',
              epoch: url.searchParams.get('epoch'),
              sequence: url.searchParams.get('sequence'),
            },
          })
        )
          return
        return new Response('WebSocket upgrade required', { status: 426 })
      }
      if (inspector && url.pathname === '/__one/cursor') {
        if (!isSameOriginDevRequest(request)) return new Response(null, { status: 403 })
        if (server.upgrade(request, { data: { kind: 'cursor' } })) return
        return new Response('WebSocket upgrade required', { status: 426 })
      }
      if (url.pathname === deferredRoutePath)
        return serveDeferredRoute(url.searchParams, engine.routeBundle)
      if (
        url.pathname === '/__one/client.js' ||
        url.pathname === '/__one/client.js.map'
      ) {
        await engine.waitForUpdates()
        const bundle = await engine.getBundle()
        return new Response(url.pathname.endsWith('.map') ? bundle.map : bundle.code, {
          headers: {
            'content-type': url.pathname.endsWith('.map')
              ? 'application/json'
              : 'text/javascript',
            'cache-control': 'no-store',
          },
        })
      }
      let response = await ssr.fetch(request)
      if (
        request.method === 'GET' &&
        response?.headers.get('content-type')?.startsWith('text/html')
      ) {
        void engine
          .prepareRoutes(ssr.clientModules(url.pathname))
          .catch((error: unknown) => {
            console.error('[one] failed to compile browser routes:', error)
          })
      }
      if (
        options.documentHeaders &&
        response?.headers.get('content-type')?.startsWith('text/html')
      ) {
        const headers = new Headers(response.headers)
        for (const [name, value] of new Headers(options.documentHeaders))
          headers.set(name, value)
        response = new Response(response.body, {
          status: response.status,
          statusText: response.statusText,
          headers,
        })
      }
      if (response && response.status !== 404) return response
      if (request.method === 'GET' || request.method === 'HEAD') {
        const pathname = decodeAssetPath(url.pathname)
        if (pathname) {
          const path = resolve(publicRoot, `.${pathname}`)
          const offset = relative(publicRoot, path)
          if (!leavesFolder(offset)) {
            const asset = file(path)
            if (await asset.exists()) return new Response(asset)
          }
        }
      }
      return response ?? new Response('Not Found', { status: 404 })
    },
    websocket: {
      open(socket) {
        const data = socket.data
        if (data.kind === 'native') {
          void native?.then((routes) => routes.socket.open(socket, data))
          return
        }
        if (data.kind === 'cursor') return
        void engine
          ?.revision()
          .then((revision) => {
            if (socket.readyState !== 1) return
            if (
              data.epoch === revision.epoch &&
              data.sequence === String(revision.sequence)
            )
              clients.add(socket)
            else socket.send(JSON.stringify({ type: 'reload' }))
          })
          .catch(() => socket.close(1011, 'development server closed'))
      },
      message(socket, raw) {
        if (socket.data.kind === 'native') {
          void native?.then((routes) => routes.socket.message(socket, raw))
          return
        }
        if (typeof raw !== 'string') return
        const message = parseJsonObject(raw)
        if (!message || !('type' in message)) return
        if (socket.data.kind === 'cursor') {
          if (
            message.type === 'cursor-position' &&
            'file' in message &&
            typeof message.file === 'string' &&
            'line' in message &&
            typeof message.line === 'number' &&
            Number.isFinite(message.line) &&
            'column' in message &&
            typeof message.column === 'number' &&
            Number.isFinite(message.column)
          )
            publishEvent('one:cursor-highlight', {
              file: message.file,
              line: message.line,
              column: message.column,
            })
          else if (message.type === 'cursor-clear')
            publishEvent('one:cursor-highlight', { clear: true })
        } else if (
          message.type === 'devtools-event' &&
          'event' in message &&
          message.event === 'one:route-error' &&
          'data' in message
        ) {
          console.error('[one] route failed to load:', message.data)
        }
      },
      close(socket) {
        if (socket.data.kind === 'native')
          void native?.then((routes) => routes.socket.close(socket))
        else if (socket.data.kind === 'cursor')
          publishEvent('one:cursor-highlight', { clear: true })
        else clients.delete(socket)
      },
    },
  })
  const serverUrl = options.serverUrl ?? server.url.origin
  try {
    const environment = webEnvironment({
      root,
      oneOptions,
      environment: options.clientEnvironment,
      target: 'client',
      mode: 'development',
      serverUrl,
    })
    const platformFiles = webPlatform(root, oneOptions.config?.tsConfigPaths !== false)
    const plugins = [
      entry.plugin,
      ...(await userBunPlugins(oneOptions.bun?.plugins, root, 'browser', 'development')),
      ...rendering.clientPlugins,
      ...(inspector ? [sourceInspector(root)] : []),
      environmentAliases(root, oneOptions.alias),
      css.plugin,
      loaderClient(root, routerRoot, oneOptions.alias, platformFiles),
      clientTreeShake(root, routerRoot),
      background.plugin,
      environmentGuard(oneOptions.environmentGuards),
      imageData(root, options.publicDir ?? 'public'),
      importMetaGlob(root, oneOptions.config?.tsConfigPaths !== false),
      rawResource(root, options.publicDir),
      resources.plugin,
      webAliases(entry.renderer),
      platformFiles,
      ...environment.plugins,
    ]
    const workerPlugins = plugins.map((plugin) =>
      plugin === css.plugin ? postcssPlugin(root, 'development') : plugin,
    )
    loadWorker = async (file) => {
      if (!background.workers.has(file)) return
      const outputs = await background.bundle({
        files: [file],
        plugins: workerPlugins,
        conditions: oneOptions.bun?.conditions,
        define: { __DEV__: 'true', ...environment.define },
      })
      return outputs.find((output) => output.kind === 'entry-point')
    }
    engine = await createWebDevEngine({
      root,
      entry: `virtual:${entry.id}`,
      platform: 'web',
      refreshRouteRoot: join(root, routerRoot),
      watch: options.watch,
      cacheDir: options.cacheDir,
      bun: options.bun ?? bunExecutable,
      serverUrl,
      hotPath: '/__one/hot',
      define: environment.define,
      conditions: oneOptions.bun?.conditions,
      plugins,
      onUpdate: publish,
    })
    ssr = await createDevSsr({
      root,
      projectRoutes,
      oneOptions,
      watch: options.watch,
      flags: options.flags,
      client: { entry: '/__one/client.js', css: [webSsrCssPath] },
      publicDir: options.publicDir,
      environment: options.serverEnvironment,
      serverUrl,
      plugins: rendering.serverPlugins,
      renderer: rendering.renderer,
      beforeBuild: engine.waitForUpdates,
      pendingRequests: () => server.pendingRequests,
      onUpdate(_affected, routes) {
        if (routes.refetch.length || routes.reload.length) {
          const message = JSON.stringify({
            type: 'loader-update',
            refetch: routes.refetch,
            reload: routes.reload,
          })
          for (const client of clients) client.send(message)
        }
        if (!routes.routeFilesChanged) return
        const next = entry.signature()
        if (next === signature) return
        const previous = signature
        signature = next
        void engine?.update([`one-virtual:${entry.id}`]).catch((error: unknown) => {
          if (signature === next) signature = previous
          publish({
            type: 'error',
            message: error instanceof Error ? error.message : String(error),
          })
        })
      },
    })
  } catch (error) {
    server.stop(true)
    await Promise.allSettled([ssr?.close(), engine?.close()])
    throw error
  }
  return {
    url: server.url,
    async close() {
      server.stop(true)
      await Promise.all([
        ssr?.close(),
        engine?.close(),
        native?.then((routes) => routes.close()),
      ])
    },
  }
}

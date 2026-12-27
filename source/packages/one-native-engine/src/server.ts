import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { bunExecutable } from '@one/bundler/bun-process'
import { selectByteRange } from '@one/bundler/file-assets'
import { frameworkFile } from '@one/bundler/framework-files'
import { basename, extname, join, modulePath, resolve } from '@one/bundler/host-paths'
import { serve, type ServerWebSocket } from 'bun'
import { SourceMapTrace } from '../../one-bundler/src/sourceMap'
import { packedEngineInputDirectory } from './appInput'
import { servedNativeAssetPlugin } from './assets'
import { createNativeDevEngine, type NativeEngineOptions } from './engine'
import { FEEDBACK_PATH, receiveFeedback } from './feedbackInbox'
import { parseJsonObject } from './json'
import {
  deferredRouteNativeRevisionParam,
  deferredRoutePath,
  isSameOriginDevRequest,
  nativeDevStatus,
  nativeSwiftInputsParam,
  peachReleasePath,
  serveDeferredRoute,
  type NativeSocketData,
} from './nativeDevRequest'
import { openEditor } from './openEditor'
import { lazySdkFacadeGlobals } from './sdkFacadeGlobals'
import type { NativeAppManifest } from '@one/bundler/project-options'

async function readStack(request: Request) {
  if (
    request.method !== 'POST' ||
    request.headers.get('content-type') !== 'application/json'
  )
    return
  if (!request.body) return
  const reader = request.body.pipeThrough(new TextDecoderStream()).getReader()
  let body = ''
  for (;;) {
    const chunk = await reader.read()
    if (chunk.done) break
    body += chunk.value
    if (body.length > 64 * 1024) {
      await reader.cancel()
      return
    }
  }
  const parsed = parseJsonObject(body)
  if (typeof parsed?.message === 'string') return parsed.message
}

function symbolicate(
  message: string,
  engine: Awaited<ReturnType<typeof createNativeDevEngine>>,
) {
  const maps = new Map<string, SourceMapTrace>()
  let sourceFile: string | undefined
  const stack = message.replace(
    /(one-native:\/\/[^\s():]+):([1-9]\d{0,8}):([1-9]\d{0,8})\b/g,
    (frame, url: string, line: string, column: string) => {
      let map = maps.get(url)
      if (!map) {
        const source = engine.getSourceMap(url)
        if (!source) return frame
        map = new SourceMapTrace(source)
        maps.set(url, map)
      }
      const original = map.position(Number(line) - 1, Number(column) - 1)
      if (!original) return frame
      const location = `:${original.line + 1}:${original.column + 1}`
      if (!sourceFile && original.source.startsWith('file:')) {
        sourceFile = modulePath(fileURLToPath(original.source)) + location
      }
      return original.source + location
    },
  )
  return { stack, sourceFile }
}

type PeachDevCompiler = {
  createPeachDevBundle: (
    options: Parameters<typeof import('./peachHosted').createPeachDevBundle>[0],
  ) => Promise<{
    files: Map<string, Blob>
    revision():
      | { epoch: string; sequence: number }
      | Promise<{ epoch: string; sequence: number }>
    getBundle(): Promise<{ code: string; swiftInputs?: string }>
    routeBundle(
      nativeRevision: string | null,
      ...args: Parameters<
        Awaited<ReturnType<typeof createNativeDevEngine>>['routeBundle']
      >
    ): Promise<
      | Awaited<
          ReturnType<Awaited<ReturnType<typeof createNativeDevEngine>>['routeBundle']>
        >
      | { stale: { epoch: string; sequence: number } }
    >
    regenerate(): Promise<void>
    close(): Promise<void>
  }>
}

async function loadPeachCompiler(
  root: string,
  platform: 'ios' | 'android',
): Promise<PeachDevCompiler> {
  // only a source checkout can link an app-specific Swift host for iOS.
  if (
    platform === 'android' ||
    basename(frameworkFile('packages/peach-engine')) === packedEngineInputDirectory
  ) {
    return import('./peachHosted')
  }
  const source = frameworkFile('packages/one-native-engine/src/')
  const entry = createRequire(source).resolve('@one/native-engine/peach', {
    paths: [root, source],
  })
  return import(pathToFileURL(entry).href)
}

type NativeClient = Pick<ServerWebSocket<unknown>, 'send' | 'readyState' | 'terminate'>

function nativeAssetResponse(
  request: Request,
  asset: Blob,
  policy: Record<string, string>,
) {
  const headers = {
    ...policy,
    'accept-ranges': 'bytes',
    'content-type': asset.type,
    'content-length': String(asset.size),
  }
  if (request.method === 'HEAD') return new Response(null, { headers })
  const range = selectByteRange(
    request.method === 'GET' && !request.headers.has('if-range')
      ? request.headers.get('range')
      : null,
    asset.size,
  )
  if (!range) return new Response(asset, { headers })
  return new Response(
    range.status === 206 ? asset.slice(range.start, range.end + 1, asset.type) : null,
    { status: range.status, headers: { ...headers, ...range.headers } },
  )
}

// the native bundle, its live updates, the hosted preview's build and the error tools,
// mountable in any Bun server that forwards its requests and native sockets
export function createNativeDevRoutes(
  options: NativeEngineOptions & {
    serverUrl: string
    editor?: string
    nativeApp?: NativeAppManifest
    serveDOM?: (path: string) => Promise<Blob | undefined>
  },
) {
  const clients = new Set<NativeClient>()
  const compileErrors = new Map<Set<NativeClient>, string>()
  // clients that joined from an older revision during a compile error reload once it clears
  const staleClients = new Set<NativeClient>()
  const url = options.serverUrl
  // each platform generates its own entry and owns its route revisions and hot socket.
  const previews = { ios: preview('ios'), android: preview('android') }
  const releaseFiles = new Map<string, Blob>()
  const hosted = Object.values(previews)
  const clientGroups = [clients, ...hosted.map(({ targets }) => targets)]
  function preview(platform: 'ios' | 'android') {
    const targets = new Set<NativeClient>()
    const query = '?host=peach&platform=' + platform
    let pending: ReturnType<typeof create> | undefined
    let files: Map<string, Blob> | undefined
    async function create() {
      const { createPeachDevBundle } = await loadPeachCompiler(options.root, platform)
      const engine = await createPeachDevBundle({
        root: options.root,
        platform,
        output: join(options.cacheDir, 'peach', platform),
        bun: options.bun ?? bunExecutable,
        dependencyRoot: options.dependencyRoot,
        origin: url,
        serverUrl: url,
        hotPath: '/native.hot' + query,
        deferredRouteUrl: new URL(deferredRoutePath + query, url).href,
        // a production React renderer cannot refresh components in place
        onUpdate: (update) =>
          send(targets, update.type === 'update' ? { type: 'reload' } : update),
      })
      files = engine.files
      return engine
    }
    return {
      targets,
      ready: () =>
        (pending ??= create().catch((error: unknown) => {
          pending = undefined
          throw error
        })),
      get pending() {
        return pending
      },
      file: (path: string) => files?.get(path),
    }
  }
  function send(
    targets: Set<NativeClient>,
    update:
      | Parameters<NonNullable<NativeEngineOptions['onUpdate']>>[0]
      | { type: 'reload' },
  ) {
    if (update.type === 'error') {
      if (compileErrors.get(targets) === update.message) return
      compileErrors.set(targets, update.message)
      console.error(update.message)
    } else if (update.type !== 'building') {
      compileErrors.delete(targets)
    }
    const data = JSON.stringify(
      update.type === 'update' ? { type: 'update', code: update.bundle.code } : update,
    )
    const resolved = update.type === 'update' || update.type === 'reload'
    for (const client of targets)
      client.send(resolved && staleClients.delete(client) ? '{"type":"reload"}' : data)
  }
  const noStore = { 'cache-control': 'no-store' }
  const assets = new Map<string, Blob>()
  const splash = options.nativeApp?.splash
  const fonts = options.nativeApp?.fonts ?? []
  const launchAssets = new Map<string, string>()
  const launchAsset = (source: string, suffix = extname(source)) => {
    const file = resolve(options.root, source)
    const key = createHash('sha256').update(file).digest('hex') + suffix
    launchAssets.set(`/assets/${key}`, file)
    return key
  }
  const splashImage = (source: string | undefined) => source && launchAsset(source)
  const bundleIdentifier = options.nativeApp?.ios?.bundleId
  const launchManifest = (splash || fonts.length > 0 || bundleIdentifier) && {
    metadata: { oneNativeApp: true },
    extra: {
      expoClient: {
        name: options.nativeApp?.displayName ?? options.nativeApp?.name,
        userInterfaceStyle: options.nativeApp?.userInterfaceStyle,
        // a shared host keeps each app's data in a container named by this
        ios: bundleIdentifier
          ? {
              bundleIdentifier,
              // a simulator words its permission prompt with the app's own purpose
              infoPlist: {
                NSMicrophoneUsageDescription:
                  options.nativeApp?.audio?.microphone ??
                  options.nativeApp?.speech?.microphone,
              },
            }
          : undefined,
        // the binary's embedded faces, under the file names their families fall back to
        plugins: [
          [
            'expo-font',
            { fonts: fonts.map((file) => launchAsset(file, '/' + basename(file))) },
          ],
        ],
        splash: splash && {
          image: splashImage(splash.source),
          backgroundColor: splash.backgroundColor,
          backgroundImage: splashImage(splash.backgroundImage),
          imageWidth: splash.width,
          resizeMode: splash.resizeMode,
          dark: splash.dark && {
            backgroundColor: splash.dark.backgroundColor,
            backgroundImage: splashImage(splash.dark.backgroundImage),
            image: splashImage(splash.dark.source),
          },
        },
      },
    },
  }
  // the preview page is cross-origin isolated and reads these from another origin
  // (including Range requests for on-demand .picu1 / .wasm segments)
  const peachHeaders = {
    ...noStore,
    'access-control-allow-origin': '*',
    'access-control-allow-methods': 'GET, HEAD, OPTIONS',
    'access-control-allow-headers': 'Range',
    'access-control-expose-headers':
      'Accept-Ranges, Content-Length, Content-Range, One-Dev-Epoch, One-Dev-Sequence',
    'cross-origin-resource-policy': 'cross-origin',
  }
  const serveAssets = servedNativeAssetPlugin(options, (file) => {
    const bytes = readFileSync(file)
    const key = createHash('sha256').update(bytes).digest('hex') + extname(file)
    assets.set(key, new Blob([bytes], { type: Bun.file(file).type }))
    return {
      loader: 'js',
      contents: `const url = new URL(globalThis.__oneNativeHost?.bundleURL ?? ${JSON.stringify(url)});
url.pathname = '/native.bundle';
url.searchParams.set('asset', ${JSON.stringify(key)});
module.exports = url.href;`,
      watchFiles: [file],
    }
  })
  let device: ReturnType<typeof createNativeDevEngine> | undefined
  const ready = () =>
    (device ??= createNativeDevEngine({
      ...options,
      serverUrl: url,
      plugins: [
        serveAssets,
        { name: 'one:sdk-globals', syntax: lazySdkFacadeGlobals },
        ...(options.plugins ?? []),
      ],
      onUpdate(update) {
        send(clients, update)
        options.onUpdate?.(update)
      },
    }).catch((error: unknown) => {
      device = undefined
      throw error
    }))

  // undefined when the request is not a native one; 'upgraded' once its socket is taken
  async function fetch(
    request: Request,
    upgrade: (data: NativeSocketData) => boolean,
  ): Promise<Response | 'upgraded' | undefined> {
    const { pathname, searchParams } = new URL(request.url)
    const peach =
      searchParams.get('host') === 'peach' &&
      (searchParams.get('platform') === 'android' ? 'android' : 'ios')
    if (request.method === 'OPTIONS') {
      return new Response(null, { status: 204, headers: peachHeaders })
    }
    if (pathname === '/native.hot' && request.headers.get('upgrade') === 'websocket') {
      return upgrade({
        kind: 'native',
        epoch: searchParams.get('epoch'),
        sequence: searchParams.get('sequence'),
        peach,
      })
        ? 'upgraded'
        : new Response(null, { status: 400 })
    }
    try {
      if (pathname === '/status' && options.platform === 'ios') {
        return nativeDevStatus(
          options.root,
          options.nativeApp?.displayName ?? options.nativeApp?.name,
        )
      }
      if (pathname === '/manifest' && launchManifest)
        return Response.json(launchManifest, { headers: peachHeaders })
      const launchFile = launchAssets.get(pathname)
      if (launchFile)
        return nativeAssetResponse(request, Bun.file(launchFile), peachHeaders)
      if (options.serveDOM && pathname.startsWith('/_one/dom/')) {
        await ready()
        const file = await options.serveDOM(pathname)
        return file
          ? new Response(file, { headers: { ...noStore, 'content-type': file.type } })
          : new Response(null, { status: 404 })
      }
      if (pathname === '/native.symbolicate' || pathname === '/native.open-source') {
        if (pathname === '/native.open-source' && !isSameOriginDevRequest(request))
          return new Response(null, { status: 403, headers: noStore })
        const [engine, message] = await Promise.all([ready(), readStack(request)])
        if (message === undefined) return new Response(null, { status: 400 })
        const { stack, sourceFile } = symbolicate(message, engine)
        if (pathname === '/native.symbolicate')
          return Response.json({ stack, canOpen: !!sourceFile }, { headers: noStore })
        if (!sourceFile) return new Response(null, { status: 404, headers: noStore })
        openEditor(sourceFile, options.editor)
        return new Response(null, { status: 204, headers: noStore })
      }
      if (peach && pathname === peachReleasePath) {
        const { buildPeachHostedRelease } = await import('./peachHosted')
        const { code, files, server, serverPaths } = await buildPeachHostedRelease({
          root: options.root,
          platform: peach,
          output: join(options.cacheDir, 'peach-release', peach),
          bun: options.bun ?? bunExecutable,
          dependencyRoot: options.dependencyRoot,
          origin: url,
        })
        for (const [path, file] of files) releaseFiles.set(path, file)
        return Response.json(
          {
            code,
            // where the release reads each file, and where this server has it now
            files: [
              ...[...files.keys()].map((path) => ({
                url: url + path,
                source: url + path,
              })),
              ...[...serverPaths].map((path) => ({
                url: new URL(path, server).href,
                source: url + path,
              })),
            ],
          },
          { headers: peachHeaders },
        )
      }
      if (peach && (pathname === '/native.bundle' || pathname === deferredRoutePath)) {
        const flavor = await previews[peach].ready()
        if (pathname === '/native.bundle') {
          const { code, swiftInputs } = await flavor.getBundle()
          const expected = searchParams.get(nativeSwiftInputsParam)
          if (expected !== null && expected !== swiftInputs)
            return new Response('The One bundle uses different Swift inputs', {
              status: 409,
              headers: peachHeaders,
            })
          return new Response(code, {
            headers: {
              ...peachHeaders,
              'content-type': 'application/javascript',
              ...(swiftInputs && { 'One-Swift-Inputs': swiftInputs }),
            },
          })
        }
        return await serveDeferredRoute(
          searchParams,
          (...args) =>
            flavor.routeBundle(
              searchParams.get(deferredRouteNativeRevisionParam),
              ...args,
            ),
          peachHeaders,
        )
      }
      if (pathname === '/native.bundle' && searchParams.has('asset')) {
        const asset = assets.get(searchParams.get('asset')!)
        if (!asset) return new Response(null, { status: 404 })
        return nativeAssetResponse(request, asset, {
          'cache-control': 'public, max-age=31536000, immutable',
        })
      }
      const file =
        previews.ios.file(pathname) ??
        previews.android.file(pathname) ??
        releaseFiles.get(pathname)
      if (file) return nativeAssetResponse(request, file, peachHeaders)
      if (pathname !== '/native.bundle' && pathname !== '/native.map') return
      const bundle = await (await ready()).getBundle()
      return pathname === '/native.map'
        ? new Response(bundle.map, {
            headers: { ...noStore, 'content-type': 'application/json' },
          })
        : new Response(bundle.code, {
            headers: { ...noStore, 'content-type': 'application/javascript' },
          })
    } catch (error) {
      console.error(
        `[one-native-engine] ${request.method} ${pathname} failed:`,
        error instanceof Error ? (error.stack ?? error.message) : error,
      )
      return new Response(error instanceof Error ? error.message : String(error), {
        status: 500,
        headers: peach ? peachHeaders : undefined,
      })
    }
  }

  return {
    get ready() {
      return ready()
    },
    fetch,
    socket: {
      open(client: NativeClient, data: NativeSocketData) {
        const preview = data.peach && previews[data.peach]
        const engine = preview ? preview.ready() : ready()
        void engine
          .then((engine) => engine.revision())
          .then(({ epoch, sequence }) => {
            if (client.readyState !== WebSocket.OPEN) return
            const targets = preview ? preview.targets : clients
            const message = compileErrors.get(targets)
            const stale = data.epoch !== epoch || data.sequence !== String(sequence)
            if (message !== undefined) {
              client.send(JSON.stringify({ type: 'error', message }))
              if (stale) staleClients.add(client)
            } else if (stale) {
              client.send('{"type":"reload"}')
              return
            }
            targets.add(client)
          })
          .catch(() => client.terminate())
      },
      close(client: NativeClient) {
        for (const targets of clientGroups) targets.delete(client)
        staleClients.delete(client)
      },
      message(client: NativeClient, data: string | Buffer) {
        if (typeof data !== 'string') return
        const parsed = parseJsonObject(data)
        if (parsed?.type !== 'console') return
        const { level, message } = parsed
        if (
          typeof message !== 'string' ||
          (level !== 'log' &&
            level !== 'info' &&
            level !== 'warn' &&
            level !== 'error' &&
            level !== 'debug')
        )
          return
        void ready().then(
          (engine) => console[level](symbolicate(message, engine).stack),
          () => client.terminate(),
        )
      },
    },
    reload() {
      for (const targets of clientGroups)
        for (const client of targets) client.send('{"type":"reload"}')
    },
    async regeneratePeach() {
      await Promise.all(
        hosted.map(({ pending }) => pending?.then((flavor) => flavor.regenerate())),
      )
    },
    async close() {
      await Promise.all([
        device?.then((engine) => engine.close()),
        ...hosted.map(({ pending }) => pending?.then((flavor) => flavor.close())),
      ])
    },
  }
}

export type NativeDevRoutes = ReturnType<typeof createNativeDevRoutes>

export async function createNativeDevServer(
  options: Omit<Parameters<typeof createNativeDevRoutes>[0], 'serverUrl'> & {
    serverUrl?: string
    port?: number
    host?: string
  },
) {
  const server = serve<NativeSocketData>({
    hostname: options.host ?? '127.0.0.1',
    port: options.port ?? 0,
    idleTimeout: 0,
    async fetch(request, server): Promise<Response | undefined> {
      if (new URL(request.url).pathname === FEEDBACK_PATH)
        return receiveFeedback(request, options.root)
      const response = await routes.fetch(request, (data) =>
        server.upgrade(request, { data }),
      )
      if (response === 'upgraded') return
      return response ?? new Response(null, { status: 404 })
    },
    websocket: {
      idleTimeout: 0,
      maxPayloadLength: 100 * 1024 * 1024,
      open: (client) => routes.socket.open(client, client.data),
      close: (client) => routes.socket.close(client),
      message: (client, data) => routes.socket.message(client, data),
    },
  })
  const url = options.serverUrl ?? server.url.origin
  const routes = createNativeDevRoutes({ ...options, serverUrl: url })
  const engine = await routes.ready.catch(async (error: unknown) => {
    await server.stop(true)
    throw error
  })
  return {
    url,
    engine,
    reload: routes.reload,
    regeneratePeach: routes.regeneratePeach,
    async close() {
      await server.stop(true)
      await routes.close()
    },
  }
}

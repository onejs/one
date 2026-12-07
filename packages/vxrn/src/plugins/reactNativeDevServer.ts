import type { Connect, Plugin, ViteDevServer } from 'vite'
import { WebSocketServer, type WebSocket } from 'ws'
import { createMessageSocket } from '@vxrn/utils'
import {
  expoClientFromNativeApp,
  type NativeAppManifest,
} from '@vxrn/utils/nativeAppManifest'
import type { NativePlatform } from '@vxrn/utils/platformEnv'
import {
  addConnectedNativeClient,
  removeConnectedNativeClient,
} from '../utils/connectedNativeClients'
import type { VXRNOptionsFilled } from '../config/getOptionsFilled'
import { URL } from 'node:url'
import { createRequire } from 'node:module'
import { extname, join, resolve, sep } from 'node:path'
import { randomUUID } from 'node:crypto'
import { existsSync, readFileSync, statSync } from 'node:fs'
import { readFile } from 'node:fs/promises'
import { createDevMiddleware } from '@react-native/dev-middleware'
import { createNativeDevEngine } from '../utils/createNativeDevEngine'
import { nativeDevBytecodeCompiler } from '../utils/compileNativeDevBytecode'
import { getBoundPort } from '../utils/getBoundPort'
import {
  getNativeFramePlatform,
  isNativeBundleFrame,
  symbolicateNativeStack,
  type NativeStackFrame,
} from '../utils/symbolicateNativeStack'

type ClientMessage = {
  type: 'client-log'
  level: 'log' | 'error' | 'info' | 'debug' | 'warn'
  data: string[]
}

type NativeHmrSocket = WebSocket & {
  vxrnClientId: string
  vxrnPlatform: NativePlatform
}

// metro's asset server answers `/assets/<path>` for any asset file inside the
// project root, registered by the bundle or not.
function getProjectAssetFile(
  root: string,
  pathname: string
): { filePath: string; type: string } | undefined {
  const filePath = resolve(root, pathname.slice('/assets/'.length))
  if (!filePath.startsWith(resolve(root) + sep)) return
  const type = extname(filePath).slice(1)
  if (getNativeAssetContentType(type) === 'application/octet-stream') return
  if (!existsSync(filePath) || !statSync(filePath).isFile()) return
  return { filePath, type }
}

export function getNativeAssetContentType(type: string): string {
  switch (type.toLowerCase()) {
    case 'bmp':
      return 'image/bmp'
    case 'gif':
      return 'image/gif'
    case 'glb':
      return 'model/gltf-binary'
    case 'jpeg':
    case 'jpg':
      return 'image/jpeg'
    case 'json':
      return 'application/json'
    case 'mp4':
      return 'video/mp4'
    case 'otf':
      return 'font/otf'
    case 'png':
      return 'image/png'
    case 'svg':
      return 'image/svg+xml'
    case 'ttf':
      return 'font/ttf'
    case 'txt':
      return 'text/plain'
    case 'webp':
      return 'image/webp'
    case 'woff':
      return 'font/woff'
    case 'woff2':
      return 'font/woff2'
    default:
      return 'application/octet-stream'
  }
}

export function createReactNativeDevServerPlugin(
  options?: Partial<
    Pick<VXRNOptionsFilled, 'cacheDir' | 'debugBundle' | 'debugBundlePaths' | 'entries'>
  >
): Plugin {
  // one plugin instance serves every server across vite restarts, which
  // creates the new server before closing the old one, so closers queue oldest first
  const serverClosers: Array<() => Promise<void>> = []

  return {
    name: 'vite-plugin-react-native-server',

    async closeServer() {
      await serverClosers.shift()?.()
    },

    configureServer(server: ViteDevServer) {
      const { host } = server.config.server
      const { root } = server.config
      const hmrWSS = new WebSocketServer({ noServer: true })
      const clientWSS = new WebSocketServer({ noServer: true })
      const messageWSS = createMessageSocket()
      const validPlatforms: Record<string, NativePlatform | undefined> = {
        ios: 'ios',
        android: 'android',
        macos: 'macos',
        linux: 'linux',
      }
      const devEngines: Record<
        string,
        Awaited<ReturnType<typeof createNativeDevEngine>> | null
      > = {}
      const devEngineCreating: Record<string, Promise<unknown> | null> = {}
      serverClosers.push(async () => {
        // let an in-flight creation land so its engine is closed too
        await Promise.allSettled(Object.values(devEngineCreating))
        const engines = Object.values(devEngines)
        for (const platform in devEngines) delete devEngines[platform]
        await Promise.allSettled(engines.map((engine) => engine?.close()))
      })
      const warnedProdBundleRequest = new Set<string>()
      const pendingReloadPlatforms = new Set<NativePlatform>()
      const compileBytecode: Partial<
        Record<'ios' | 'macos', ReturnType<typeof nativeDevBytecodeCompiler>>
      > = {}

      const devToolsSocketEndpoints = ['/inspector/device', '/inspector/debug']
      const reactNativeDevToolsUrl = `http://${typeof host === 'string' && host !== '0.0.0.0' ? host : 'localhost'}:${getBoundPort(server)}`
      const { middleware, websocketEndpoints } = createDevMiddleware({
        serverBaseUrl: reactNativeDevToolsUrl,
        logger: console,
        unstable_experiments: {
          enableStandaloneFuseboxShell: false,
        },
      })

      // an expo project's clients (dev launcher, expo-updates, peach) ask `/`,
      // `/manifest` or `/index.exp` for the evaluated app config with an
      // `expo-platform` header or `?platform=`. answer with the expo updates
      // manifest expo cli's ExpoGoManifestHandlerMiddleware serves. only apps
      // that declare expo use expo prebuild; a hoisted @expo/config alone does
      // not make a one native app an expo app.
      const projectRequire = createRequire(join(root, 'package.json'))
      const packageJsonPath = join(root, 'package.json')
      const packageJson = existsSync(packageJsonPath)
        ? JSON.parse(readFileSync(packageJsonPath, 'utf8'))
        : {}
      const hasExpo =
        Object.hasOwn(packageJson.dependencies ?? {}, 'expo') ||
        Object.hasOwn(packageJson.devDependencies ?? {}, 'expo')
      // a one app that declares no expo answers from its native.app manifest,
      // mapped to the same expo config shape.
      const nativeApp: NativeAppManifest | undefined = hasExpo
        ? undefined
        : (globalThis as any).__vxrnNativeEntryConfig?.app
      const anonymousScopeId = randomUUID()
      server.middlewares.use(async (req, res, next) => {
        if (!hasExpo && !nativeApp) return next()
        if (req.method !== 'GET' && req.method !== 'HEAD') return next()
        const url = new URL(req.url || '/', `http://${req.headers.host || 'localhost'}`)
        if (
          url.pathname !== '/' &&
          url.pathname !== '/manifest' &&
          url.pathname !== '/index.exp'
        ) {
          return next()
        }
        const header = req.headers['expo-platform'] || req.headers['exponent-platform']
        const platform =
          validPlatforms[url.searchParams.get('platform') || String(header || '')]
        if (!platform) return next()

        let expoConfigPath: string | undefined
        if (!nativeApp) {
          try {
            expoConfigPath = projectRequire.resolve('@expo/config')
          } catch {
            return next()
          }
        }

        try {
          const hostUri = req.headers.host || `localhost:${getBoundPort(server)}`
          const { exp, mainModuleName, runtimeVersion } = nativeApp
            ? {
                exp: expoClientFromNativeApp(nativeApp),
                // the vite native server answers any `.bundle` path with the
                // app entry, so `index` is what a one app's native build loads.
                mainModuleName: 'index',
                runtimeVersion: nativeApp.updates?.runtimeVersion ?? null,
              }
            : await (async () => {
                const expoRequire = createRequire(expoConfigPath!)
                const { getConfig } = expoRequire('@expo/config')
                const { resolveRelativeEntryPoint } = expoRequire('@expo/config/paths')
                const { Updates } = expoRequire('@expo/config-plugins')
                const { exp, pkg } = getConfig(root)
                return {
                  exp,
                  mainModuleName: resolveRelativeEntryPoint(root, {
                    platform,
                    pkg,
                  }) as string,
                  runtimeVersion: await Updates.getRuntimeVersionAsync(
                    root,
                    {
                      ...exp,
                      runtimeVersion: exp.runtimeVersion ?? { policy: 'sdkVersion' },
                    },
                    platform
                  ),
                }
              })()
          const manifest = JSON.stringify({
            id: randomUUID(),
            createdAt: new Date().toISOString(),
            runtimeVersion,
            launchAsset: {
              key: 'bundle',
              contentType: 'application/javascript',
              url: `http://${hostUri}/${encodeURI(mainModuleName.replace(/^\/+/, ''))}.bundle?platform=${platform}&dev=true&hot=false`,
            },
            assets: [],
            metadata: nativeApp ? { oneNativeApp: true } : {},
            extra: {
              eas: { projectId: exp.extra?.eas?.projectId ?? undefined },
              expoClient: { ...exp, hostUri },
              expoGo: {
                debuggerHost: hostUri,
                developer: { tool: 'expo-cli', projectRoot: root },
                packagerOpts: { dev: true },
                mainModuleName,
              },
              scopeKey: `@anonymous/${exp.slug}-${anonymousScopeId}`,
            },
          })

          const headers: Record<string, string> = {
            'expo-protocol-version': '0',
            'expo-sfv-version': '0',
            'cache-control': 'private, max-age=0',
          }
          const accept = String(req.headers.accept || '')
          if (accept.includes('multipart/mixed')) {
            const boundary = `vxrn-${randomUUID()}`
            res.writeHead(200, {
              ...headers,
              'content-type': `multipart/mixed; boundary=${boundary}`,
            })
            res.end(
              `--${boundary}\r\ncontent-disposition: form-data; name="manifest"\r\ncontent-type: application/json\r\n\r\n${manifest}\r\n--${boundary}--\r\n`
            )
            return
          }
          const contentType = accept.includes('application/expo+json')
            ? 'application/expo+json'
            : accept.includes('application/json')
              ? 'application/json'
              : 'text/plain'
          res.writeHead(200, { ...headers, 'content-type': contentType })
          res.end(req.method === 'HEAD' ? undefined : manifest)
        } catch (error) {
          res.writeHead(500, { 'Content-Type': 'text/plain' })
          res.end(error instanceof Error ? error.stack || error.message : String(error))
        }
      })

      // Native AssetSourceResolver requests the URL registered in the Rolldown
      // bundle. Like Metro, any other project file is served at
      // `/assets/<project-relative path>`: a splash image or font that only the
      // app config names is never in the bundle. Install this before React
      // Native's generic middleware, which otherwise terminates unknown
      // /assets requests with an HTML 404.
      server.middlewares.use(async (req, res, next) => {
        if (req.method !== 'GET' && req.method !== 'HEAD') return next()

        const rawUrl = req.url || '/'
        const rawPathname = rawUrl.split('?', 1)[0]
        if (!rawPathname.startsWith('/assets/')) return next()

        const url = new URL(rawUrl, `http://${req.headers.host || 'localhost'}`)

        // macOS and linux keep react-native internals on Platform.ios.js, so asset
        // urls say `?platform=ios` with no ios engine. ask the requested engine first, then the rest.
        const platform = validPlatforms[url.searchParams.get('platform') || '']
        const requested = platform ? devEngines[platform] : undefined
        const engines = platform
          ? [
              requested,
              ...Object.values(devEngines).filter((e) => e !== requested),
            ].filter((e) => e != null)
          : []

        let pathname: string
        try {
          pathname = decodeURIComponent(rawPathname)
        } catch {
          res.writeHead(400, { 'Content-Type': 'text/plain' })
          res.end('Invalid native asset path')
          return
        }

        const hash = url.searchParams.get('hash') || undefined
        const asset =
          engines.map((e) => e.getAsset(pathname, hash)).find(Boolean) ??
          getProjectAssetFile(root, pathname)
        if (!asset) {
          if (!engines.length) return next()
          res.writeHead(404, { 'Content-Type': 'text/plain' })
          res.end('Native asset not found')
          return
        }

        try {
          const contents = await readFile(asset.filePath)
          const headers = {
            'Cache-Control': 'no-cache',
            'Accept-Ranges': 'bytes',
            'Content-Length': String(contents.byteLength),
            'Content-Type': getNativeAssetContentType(asset.type),
          }
          // avfoundation probes remote media with byte ranges before loading it.
          // ignore unsupported range units, multipart requests and if-range without
          // a matching validator; these receive the complete representation.
          const range =
            req.method === 'GET' &&
            !req.headers['if-range'] &&
            /^bytes=(\d*)-(\d*)$/.exec(req.headers.range || '')
          if (range && (range[1] || range[2])) {
            const size = contents.byteLength
            const start = range[1]
              ? Number(range[1])
              : Math.max(0, size - Number(range[2]))
            const end =
              range[1] && range[2] ? Math.min(Number(range[2]), size - 1) : size - 1
            if (
              !Number.isSafeInteger(start) ||
              !Number.isSafeInteger(end) ||
              start > end ||
              start >= size
            ) {
              res.writeHead(416, {
                ...headers,
                'Content-Length': '0',
                'Content-Range': `bytes */${size}`,
              })
              res.end()
              return
            }
            res.writeHead(206, {
              ...headers,
              'Content-Length': String(end - start + 1),
              'Content-Range': `bytes ${start}-${end}/${size}`,
            })
            res.end(contents.subarray(start, end + 1))
            return
          }
          res.writeHead(200, headers)
          res.end(req.method === 'HEAD' ? undefined : contents)
        } catch (error) {
          console.error(
            `[vxrn] failed to serve native asset ${pathname}: ${error instanceof Error ? error.message : String(error)}`
          )
          res.writeHead(500, { 'Content-Type': 'text/plain' })
          res.end('Failed to read native asset')
        }
      })

      server.middlewares.use(middleware)

      // link up sockets
      server.httpServer?.on('upgrade', (req, socket, head) => {
        const url = req.url || ''

        // devtools sockets
        for (const endpoint of devToolsSocketEndpoints) {
          if (url.startsWith(endpoint)) {
            const wss = websocketEndpoints[endpoint]
            wss.handleUpgrade(req, socket, head, (ws) => {
              wss.emit('connection', ws, req)
            })
            return
          }
        }

        // rolldown HMR socket (used by rolldown dev() HMR client)
        if (url.startsWith('/hot')) {
          const hmrUrl = new URL(url, `http://${req.headers.host || 'localhost'}`)
          const platform = validPlatforms[hmrUrl.searchParams.get('platform') || '']
          const clientId = hmrUrl.searchParams.get('clientId')
          if (!platform || !clientId) {
            socket.destroy()
            return
          }
          hmrWSS.handleUpgrade(req, socket, head, (ws) => {
            Object.assign(ws, {
              vxrnClientId: clientId,
              vxrnPlatform: platform,
            })
            hmrWSS.emit('connection', ws, req)
          })
          return
        }

        // metro packager message socket
        if (url === '/message' || url.startsWith('/message?')) {
          messageWSS.handleUpgrade(req, socket, head, (ws) => {
            messageWSS.emit('connection', ws, req)
          })
          return
        }

        // client socket
        if (url === '/__client') {
          clientWSS.handleUpgrade(req, socket, head, (ws) => {
            clientWSS.emit('connection', ws, req)
          })
        }
      })

      hmrWSS.on('connection', async (socket: NativeHmrSocket) => {
        const currentEngine = devEngines[socket.vxrnPlatform]
        if (!currentEngine) {
          socket.close(1013, 'native dev engine unavailable')
          return
        }

        try {
          await currentEngine.engine.registerClient(socket.vxrnClientId)
        } catch (error) {
          console.error('[hmr] failed to register native client', error)
          socket.close(1011, 'native HMR registration failed')
          return
        }
        addConnectedNativeClient()
        // logged so a lost update can be told apart from a client that never
        // connected
        const clientSuffix = socket.vxrnClientId.slice(-6)
        console.info(
          `[hmr] native client connected platform=${socket.vxrnPlatform} client=...${clientSuffix}`
        )
        if (pendingReloadPlatforms.has(socket.vxrnPlatform)) {
          socket.send(JSON.stringify({ type: 'hmr:reload' }))
        }

        socket.on('message', (message) => {
          const value = message.toString()
          if (value === 'ping') {
            socket.send('pong')
            return
          }

          let update: { type?: string }
          try {
            update = JSON.parse(value)
          } catch {
            return
          }
          if (update.type === 'hmr:invalidate') {
            // the runtime could not accept an update, so restart it. the bundle
            // it fetches on the way back settles the engine's pending work
            // first, so it lands on the current output.
            socket.send(JSON.stringify({ type: 'hmr:reload' }))
          }
        })

        socket.on('close', () => {
          console.info(
            `[hmr] native client disconnected platform=${socket.vxrnPlatform} client=...${clientSuffix}`
          )
          removeConnectedNativeClient()
          currentEngine.engine.removeClient(socket.vxrnClientId).catch((error) => {
            console.error('[hmr] failed to remove native client', error)
          })
        })

        socket.on('error', (error) => {
          console.error('[hmr] error', error)
        })
      })

      clientWSS.on('connection', (socket) => {
        socket.on('message', (messageRaw) => {
          const message = JSON.parse(messageRaw.toString()) as any as ClientMessage

          switch (message.type) {
            case 'client-log': {
              // TODO temp
              if (
                message.level === 'warn' &&
                message.data[0]?.startsWith(
                  'Sending `appearanceChanged` with no listeners registered.'
                )
              ) {
                return
              }

              console.info(
                ` ①  ${message.level === 'info' ? '' : ` [${message.level}]`}`,
                ...message.data
              )
              return
            }

            default: {
              console.warn(` ①  Unknown message type`, message)
            }
          }
        })
      })

      const getDevEngine = async (platform: NativePlatform) => {
        while (!devEngines[platform]) {
          // prevent duplicate creation from concurrent requests
          if (!devEngineCreating[platform]) {
            const creating = (async () => {
              try {
                console.info(`[vxrn] creating rolldown DevEngine for ${platform}...`)
                devEngines[platform] = await createNativeDevEngine({
                  root,
                  port: getBoundPort(server),
                  host: typeof host === 'string' ? host : 'localhost',
                  platform,
                  serverUrl: `http://${typeof host === 'string' && host !== '0.0.0.0' ? host : 'localhost'}:${getBoundPort(server)}`,
                  onHmrUpdate: (update) => {
                    const msg = JSON.stringify(update)
                    // an update with no clientId is for every client on the
                    // platform: an error, or a reload after a full rebuild
                    const target = 'clientId' in update ? update.clientId : undefined
                    if (update.type === 'hmr:reload' && !target) {
                      // keep this pending until the rebuilt bundle is served.
                      // a previous app instance can leave a live socket while
                      // its replacement is still mounting and connecting.
                      pendingReloadPlatforms.add(platform)
                    }
                    let delivered = 0
                    hmrWSS.clients.forEach((client) => {
                      const nativeClient = client as NativeHmrSocket
                      if (
                        nativeClient.readyState === 1 &&
                        nativeClient.vxrnPlatform === platform &&
                        (!target || nativeClient.vxrnClientId === target)
                      ) {
                        client.send(msg)
                        delivered++
                      }
                    })
                    // otherwise a patch computed for a gone client vanishes
                    // without a trace
                    if (target && delivered === 0) {
                      console.info(
                        `[hmr] ${update.type} for client ...${target.slice(-6)} had no connected socket (dropped)`
                      )
                    }
                  },
                })
                console.info(`[vxrn] rolldown DevEngine ready for ${platform}`)
              } finally {
                // clear so a failed creation can be retried.
                devEngineCreating[platform] = null
              }
            })()
            devEngineCreating[platform] = creating
          }
          await devEngineCreating[platform]
        }
        return devEngines[platform]!
      }

      // React Native bundle handler
      const handleRNBundle: Connect.NextHandleFunction = async (req, res) => {
        const url = new URL(req.url!, `http://${req.headers.host}`)
        const platformString = url.searchParams.get('platform') || ''
        const platform = validPlatforms[platformString]

        if (!platform) {
          return
        }

        // the dev engine only ever builds a dev bundle, so honoring `dev=false`
        // here would mean a second engine per platform. production native bundles
        // come from the build command instead. say so rather than quietly serving
        // dev bytes to something that asked for production ones.
        if (
          url.searchParams.get('dev') === 'false' &&
          !warnedProdBundleRequest.has(platform)
        ) {
          warnedProdBundleRequest.add(platform)
          console.warn(
            `[vxrn] ${platform} bundle requested with dev=false, but the dev server only builds dev bundles. Serving a dev bundle. Use the build command for a production one.`
          )
        }

        // react native's default URLSession times out while waiting for a
        // silent rebuild. start its multipart stream before building, as metro
        // does, so the native loader can wait for the bundle on that stream.
        const boundary = String(req.headers.accept || '').includes('multipart/mixed')
          ? `vxrn-${randomUUID()}`
          : undefined
        let progressTimer: ReturnType<typeof setInterval> | undefined
        if (boundary) {
          res.writeHead(200, {
            'Cache-Control': 'no-store',
            'Content-Type': `multipart/mixed; boundary="${boundary}"`,
          })
          res.write('Bundling native code')
          // URLSession also enforces an idle timeout after receiving headers.
          // keep reporting the ongoing build until its final part is ready.
          progressTimer = setInterval(() => {
            res.write(
              `\r\n--${boundary}\r\nContent-Type: application/json\r\n\r\n${JSON.stringify({ status: 'Bundling' })}`
            )
          }, 10_000)
          progressTimer.unref()
          res.once('close', () => clearInterval(progressTimer))
        }
        const sendBundle = (status: number, type: string, body: string | Buffer) => {
          if (boundary) {
            res.write(
              `\r\n--${boundary}\r\nContent-Type: ${type}\r\nX-Http-Status: ${status}\r\n\r\n`
            )
            res.write(body)
            res.end(`\r\n--${boundary}--\r\n`)
          } else {
            res.writeHead(status, { 'Cache-Control': 'no-store', 'Content-Type': type })
            res.end(body)
          }
        }

        try {
          // the opt-in response trace separates bundle preparation from bytecode.
          res.emit('vxrn:bundle-phase', 'bundle:start')
          const bundle = await (await getDevEngine(platform)).getBundle()
          res.emit('vxrn:bundle-phase', 'bundle:ready')
          let body: string | Buffer = bundle.code
          if (
            (platform === 'ios' || platform === 'macos') &&
            url.searchParams.get('bytecode') === 'hermes'
          ) {
            const compile = (compileBytecode[platform] ||= nativeDevBytecodeCompiler(
              root,
              platform
            ))
            res.emit('vxrn:bundle-phase', 'bytecode:start')
            body = await compile(
              bundle,
              `${url.origin}/index.bundle?platform=${platform}`
            )
            res.emit('vxrn:bundle-phase', 'bytecode:ready')
          }
          // a client that connects after this response starts from the current
          // route map and does not need the pending reload intended for the
          // previous runtime.
          res.once('finish', () => pendingReloadPlatforms.delete(platform))

          // a DevSettings reload requests this exact URL again. native URL
          // loading may otherwise reuse the first response and restart the app
          // on a route map from before a file was added or removed.
          sendBundle(200, 'text/javascript', body)
        } catch (err) {
          console.error(` Error building React Native bundle`)
          console.error(err)
          console.error(
            `\n\n  Note, some errors may happen due to a stale Vite cache, you may want to try re-running with the "--clean" flag`
          )
          sendBundle(
            500,
            'text/plain',
            err instanceof Error ? err.stack || err.message : String(err)
          )
        } finally {
          clearInterval(progressTimer)
        }
      }

      // handle any metro bundle request
      server.middlewares.use((req, res, next) => {
        if (req.url?.split('?')[0].endsWith('.bundle')) {
          handleRNBundle(req, res, next)
        } else {
          next()
        }
      })

      // resolve a device stack back to authored files through the dev bundle's
      // source map. react native posts here from LogBox and from console traces.
      server.middlewares.use('/symbolicate', async (req, res) => {
        try {
          const chunks: Buffer[] = []
          for await (const chunk of req) chunks.push(chunk as Buffer)
          const body: { stack?: NativeStackFrame[] } = JSON.parse(
            Buffer.concat(chunks).toString('utf8')
          )
          const stack = body.stack
          if (!Array.isArray(stack)) {
            throw new Error('expected a `stack` array in the request body')
          }

          const bundleFrame = stack.find((frame) => isNativeBundleFrame(frame.file))
          if (!bundleFrame) {
            // nothing in this stack came from the bundle, so there is nothing to
            // resolve. hand it straight back rather than inventing frames.
            res.writeHead(200, { 'Content-Type': 'application/json' })
            res.end(JSON.stringify({ stack, codeFrame: null }))
            return
          }

          const framePlatform = getNativeFramePlatform(bundleFrame.file)
          const platform = validPlatforms[framePlatform ?? '']
          if (!platform) {
            throw new Error(
              `could not tell which platform "${bundleFrame.file}" was bundled for`
            )
          }

          const map = await (await getDevEngine(platform)).getSourceMap()
          res.writeHead(200, { 'Content-Type': 'application/json' })
          res.end(JSON.stringify(symbolicateNativeStack(stack, map)))
        } catch (err) {
          console.error(`[vxrn] symbolicate failed`, err)
          res.writeHead(500, { 'Content-Type': 'application/json' })
          res.end(
            JSON.stringify({
              error: err instanceof Error ? err.message : String(err),
            })
          )
        }
      })
    },
  }
}

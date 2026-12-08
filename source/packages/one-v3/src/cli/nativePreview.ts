import { once } from 'node:events'
import { watch } from 'node:fs'
import { createServer } from 'node:http'
import { createRequire } from 'node:module'
import { dirname, join, relative, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { createBunPlugin } from '@one/bundler/bun'
import { clientTreeShake } from '@one/bundler/client-tree-shake'
import { environmentAliases } from '@one/bundler/environment-aliases'
import { frameworkFile } from '@one/bundler/framework-files'
import { createModuleGraph, trackModuleGraph } from '@one/bundler/module-graph'
import { loadOneOptions } from '@one/bundler/project-options'
import { webAliases } from '@one/bundler/web-aliases'
import { resolveWebRenderer } from '@one/bundler/web-entry'
import { webPlatform } from '@one/bundler/web-platform'
import { createWebServer } from '@one/bundler/web-server'
import { build, plugin, resolveSync } from 'bun'
import { createSwiftPreview } from 'peachsim/swift-preview'
import { generateFramework } from '../build/generate'
import type { GenerateOptions } from '../build/types'
import type { CompilerPlugin } from '@one/bundler'
import type { PageRoute } from '@one/route-manifest'

async function createNativePreview(options: GenerateOptions & { port: number }) {
  const root = resolve(options.root)
  const config = await loadOneOptions(root)
  const generated = resolve(root, options.outputDirectory ?? 'generated')
  const require = createRequire(join(root, 'package.json'))
  const loaderPathModule = createRequire(frameworkFile('packages/one-v3/src/')).resolve(
    '@one/route-manifest/loaders',
  )
  const modules = createModuleGraph()
  const alias = environmentAliases(root, config.alias)
  plugin(
    createBunPlugin(
      trackModuleGraph(
        [
          alias,
          webAliases(resolveWebRenderer(root)),
          webPlatform(root, config.config?.tsConfigPaths !== false),
        ],
        modules,
        (specifier, importer) => resolveSync(specifier, dirname(importer)),
      ),
      { name: 'ssr', consumer: 'server', mode: 'development', platform: 'web' },
    ).plugin,
  )
  const generate = () => generateFramework({ ...options, root, platform: 'ios' })
  const initial = await generate()
  if (!initial.nativeEntry) throw new Error('native preview requires a Swift root layout')
  const swift = createSwiftPreview(root)
  let graph: ReturnType<typeof generateFramework> | undefined = Promise.resolve(initial)
  let loaders: ReturnType<typeof createLoaders> | undefined
  const bundles = new Map<string, Promise<string>>()

  const watcher = watch(root, { recursive: true }, (_event, name) => {
    if (!name) return
    const path = resolve(root, name.toString())
    if (
      /(?:^|[/\\])(?:\.git|\.build|node_modules)(?:[/\\]|$)|\.d\.(?:(?:swift|kt)\.)?ts$/.test(
        name.toString(),
      ) ||
      !relative(generated, path).startsWith('..')
    )
      return
    graph = undefined
    loaders = undefined
    bundles.clear()
    for (const file of modules.invalidate(path)) delete require.cache[file]
  })

  const createLoaders = async () => {
    const { manifest, serverFiles } = await (graph ??= generate())
    const pages = manifest.pages
      .filter(({ file }) => serverFiles[file])
      .map((route): PageRoute => ({ ...route, mode: 'ssr' }))
    const load = (key: string) => async () => {
      const file = serverFiles[key]
      if (!file) throw new Error(`no server route for ${key}`)
      return import(pathToFileURL(file).href)
    }
    return createWebServer(
      {
        redirects: config.web?.redirects,
        manifest: { ...manifest, pages, api: [] },
        constants: { CACHE_KEY: '0' },
        routeToBuildInfo: {},
        routeMap: {},
        preloads: {},
        cssPreloads: {},
        loaders: {},
      },
      {
        pages: Object.fromEntries(
          [...pages, ...manifest.layouts]
            .filter(({ file }) => serverFiles[file])
            .map(({ file }) => [file, load(file)]),
        ),
        middlewares: Object.fromEntries(
          manifest.middleware
            .filter((file) => serverFiles[file])
            .map((file) => [file, load(file)]),
        ),
        api: {},
      },
    )
  }

  async function bundle(origin: string) {
    const { nativeEntry, routes, sourceRouterRoot } = await (graph ??= generate())
    if (!nativeEntry) throw new Error('native preview requires a Swift root layout')
    const nativeModules: CompilerPlugin = {
      name: 'one:swift-preview',
      resolve(specifier) {
        if (specifier === 'virtual:one/server-loader')
          return { kind: 'virtual', id: 'one/server-loader' }
      },
      load: {
        filter: /^(?:one\/server-loader)$|\.swift$/,
        async run(id, _environment, kind) {
          return {
            loader: 'js',
            contents:
              kind === 'virtual'
                ? `import { loaderRequestPath } from ${JSON.stringify(loaderPathModule)};\nexport function loaderURL(href) { const url=new URL(href,${JSON.stringify(origin)}); return new URL(loaderRequestPath({pathname:url.pathname,search:url.search,cacheKey:'0',development:true,native:true}),url.origin).href }`
                : await swift.load(id, origin),
          }
        },
      },
    }
    const host = createBunPlugin(
      [nativeModules, alias, clientTreeShake(root, sourceRouterRoot)],
      {
        name: 'ios',
        consumer: 'client',
        mode: 'production',
        platform: 'ios',
      },
    )
    const external = [
      'react',
      'react/jsx-runtime',
      'react/jsx-dev-runtime',
      'react-native',
      'peachsim/swift',
    ]
    const result = await build({
      entrypoints: [nativeEntry],
      target: 'browser',
      format: 'cjs',
      conditions: ['react-native'],
      external,
      define: {
        __DEV__: 'false',
        'process.env.NODE_ENV': '"production"',
        'process.env.ONE_PLATFORM': '"ios"',
        'process.env.ONE_CACHE_KEY': '"0"',
      },
      plugins: [host.plugin],
    })
    if (!result.success || result.outputs.length !== 1)
      throw new AggregateError(result.logs, 'native preview bundle failed')
    const source = await result.outputs[0].text()
    return swift.bundle(source, nativeEntry, external, [
      'peachsim/swift',
      ...(routes.some((route) => route.language === 'typescript') ? ['one'] : []),
    ])
  }

  const server = createServer(async (request, response) => {
    try {
      const url = new URL(request.url ?? '/', `http://${request.headers.host}`)
      if (url.pathname.endsWith('_vxrn_loader.js')) {
        const controller = new AbortController()
        response.once('close', () => controller.abort())
        const headers = new Headers()
        for (const [name, value] of Object.entries(request.headers)) {
          if (Array.isArray(value)) for (const item of value) headers.append(name, item)
          else if (value !== undefined) headers.set(name, value)
        }
        const handler = await (loaders ??= createLoaders())
        const data = await handler.fetch(
          new Request(url, {
            method: request.method,
            headers,
            signal: controller.signal,
          }),
        )
        if (!data) return response.writeHead(404).end()
        for (const [name, value] of data.headers) {
          if (name !== 'set-cookie') response.setHeader(name, value)
        }
        const cookies = data.headers.getSetCookie()
        if (cookies.length) response.setHeader('set-cookie', cookies)
        return response.writeHead(data.status).end(await data.text())
      }
      if (!url.pathname.endsWith('.bundle')) {
        if (!(await swift.serve(url.pathname, response))) response.writeHead(404).end()
        return
      }
      let pending = bundles.get(url.origin)
      if (!pending) {
        pending = bundle(url.origin).catch((error: unknown) => {
          if (bundles.get(url.origin) === pending) bundles.delete(url.origin)
          throw error
        })
        bundles.set(url.origin, pending)
      }
      response.setHeader('content-type', 'application/javascript')
      response.end(await pending)
    } catch (error) {
      response.writeHead(500).end(error instanceof Error ? error.stack : String(error))
    }
  })
  server.listen(options.port, '0.0.0.0')
  try {
    await once(server, 'listening')
  } catch (error) {
    watcher.close()
    swift.close()
    throw error
  }
  return {
    async close() {
      watcher.close()
      swift.close()
      const closed = once(server, 'close')
      server.close()
      await closed
    },
  }
}

if (import.meta.main) {
  const { values } = parseArgs({ options: { port: { type: 'string', default: '8081' } } })
  const port = Number(values.port)
  if (!Number.isInteger(port) || port < 1 || port > 65535) throw new Error('invalid port')
  const server = await createNativePreview({ root: process.cwd(), port })
  console.log(`One native preview at http://localhost:${port}`)
  const stop = () => {
    void server.close().then(() => process.exit(0))
  }
  process.once('SIGTERM', stop)
  process.once('SIGINT', stop)
}

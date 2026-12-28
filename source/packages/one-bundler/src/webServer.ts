import { publicPath, type PageRoute } from '@one/route-manifest'
import {
  loaderModuleSource,
  nativeLoaderFile,
  nativeLoaderSource,
  type LoaderResult,
  loaderRequestPath,
  parseLoaderRequest,
  routeLoaderData,
} from '@one/route-manifest/loaders'
import { matchRoute } from '@one/route-manifest/match'
import { skewRecoveryQuery } from '../../one-v3/src/router/skewRecovery'
import {
  runWithRequestContext,
  setResponseHeaders,
  trackLoaderDependencies,
} from './requestContext'
import { resolveStaticPagePath } from './staticPagePath'
import { validateLoaderSearch } from './validateLoaderSearch'
import { routeBuildKey } from './webServerContract'
import type {
  LoaderExports,
  LoaderProps,
  ReadStaticHtml,
  ReadStaticLoader,
  WebServerBuild,
  WebServerModules,
  WebServerRenderer,
  WorkerContext,
} from './webServerContract'
import type { LoaderMatch } from '@one/route-manifest/loaders'

export type { Endpoint, Middleware } from './webServerContract'

const httpMethods = [
  'GET',
  'HEAD',
  'POST',
  'PUT',
  'DELETE',
  'CONNECT',
  'OPTIONS',
  'TRACE',
  'PATCH',
]
const preloadPattern = /_\d+_preload(_css)?\.js$/
export const assetPattern =
  /\.(?:css|js|json|xml|webmanifest|wasm|woff2?|map|ico|png|jpe?g|webp|svg|gif|mp4|glb|gltf|usdz|hdr|exr|ktx2)$/i
const staticCacheControl =
  'public, max-age=0, must-revalidate, s-maxage=60, stale-while-revalidate=120'

function cacheResponse(response: Response, cacheControl: string) {
  // an upgrade carries its websocket on the original response.
  if (response.status === 101 || response.headers.has('cache-control')) return response
  const headers = new Headers(response.headers)
  headers.set('cache-control', cacheControl)
  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers,
  })
}

function asResponse(result: unknown) {
  if (result instanceof Response) return result
  if (result == null) return new Response(null)
  if (typeof result === 'string')
    return new Response(result, { headers: { 'content-type': 'text/html' } })
  return Response.json(result)
}

function loaderModule(value: LoaderResult, native: boolean, headers = new Headers()) {
  headers.set('content-type', native ? 'application/json' : 'text/javascript')
  return new Response(native ? nativeLoaderSource(value) : loaderModuleSource(value), {
    headers,
  })
}

function loaderResponse(
  response: Response,
  url: URL,
  native: boolean,
  routeId?: string,
  layouts: readonly LoaderMatch[] = [],
) {
  const location = response.headers.get('location')
  if (location && response.status >= 300 && response.status < 400) {
    let destination: URL
    try {
      destination = new URL(location, url)
    } catch {
      return response
    }
    const headers = new Headers(response.headers)
    headers.delete('content-length')
    headers.delete('content-encoding')
    return loaderModule(
      {
        kind: 'redirect',
        path:
          destination.pathname.replace(/^\/{2,}/, '/') +
          destination.search +
          destination.hash,
        status: response.status,
      },
      native,
      headers,
    )
  }
  if (
    (routeId !== undefined && response.status >= 400) ||
    response.status === 400 ||
    response.status === 401 ||
    response.status === 403
  ) {
    const headers = new Headers(response.headers)
    headers.delete('content-length')
    headers.delete('content-encoding')
    headers.set('cache-control', 'no-store')
    return loaderModule(
      routeLoaderData(undefined, layouts, {
        status: response.status,
        routeId,
        message:
          response.statusText ||
          (response.status === 400
            ? 'Bad Request'
            : response.status === 401 || response.status === 403
              ? 'Unauthorized'
              : undefined),
      }),
      native,
      headers,
    )
  }
  return response
}

function formatAggregateError(error: AggregateError): string {
  const nonWarnings = error.errors.filter(
    (entry) =>
      !(
        typeof entry === 'object' &&
        entry !== null &&
        'level' in entry &&
        entry.level === 'warning'
      ),
  )
  const items = (nonWarnings.length ? nonWarnings : error.errors).map((entry) => {
    if (entry instanceof Error) return entry.message
    if (
      typeof entry === 'object' &&
      entry !== null &&
      'message' in entry &&
      typeof entry.message === 'string'
    ) {
      const pos =
        'position' in entry &&
        typeof entry.position === 'object' &&
        entry.position !== null &&
        'file' in entry.position &&
        typeof entry.position.file === 'string'
          ? ` (${entry.position.file}${'line' in entry.position && typeof entry.position.line === 'number' ? `:${entry.position.line}` : ''})`
          : ''
      return `${entry.message}${pos}`
    }
    return String(entry)
  })
  return `${error.message || 'AggregateError'}: ${items.join('; ')}`
}

function internalError(error: unknown) {
  // bun consumes BuildMessage entries on the first console.error(aggregateError) call,
  // printing nothing on subsequent requests; format them explicitly so errors stay visible.
  if (error instanceof AggregateError && error.errors.length) {
    console.error('[one] Request failed:', formatAggregateError(error))
  } else {
    console.error('[one] Request failed:', error)
  }
  return new Response('Internal Server Error', {
    status: 500,
    statusText: 'Internal Server Error',
  })
}

function notFoundKey(route: PageRoute) {
  return publicPath(route.segments).replace(/\[([^\]]+)\]/g, ':$1')
}

export function createWebServer(
  info: WebServerBuild,
  modules: WebServerModules,
  loadRenderer?: () => Promise<WebServerRenderer>,
  getSetupPromise?: () => Promise<unknown>,
  onLoaderDependency?: (file: string, dependency: string) => void,
  publicFile?: (
    pathname: string,
    request: Request,
    env: WorkerContext['env'],
  ) => (() => Promise<Response>) | undefined,
) {
  const pages = info.manifest.pages.filter((route) => !route.slot && !route.intercept)
  const rootMiddleware = info.rootMiddleware ?? []
  const notFoundPages = pages.filter(
    (route) => route.segments.at(-1)?.kind === 'notFound',
  )
  const redirects =
    info.redirects?.map((redirect) => ({
      ...redirect,
      regex: new RegExp(
        '^' +
          redirect.source
            .replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
            .replace(/:(\w+)/g, '(?<$1>[^/]+)') +
          '$',
      ),
    })) ?? []
  const maxLoaderCacheEntries = 4096
  let renderer: Promise<WebServerRenderer> | undefined
  const getRenderer = () =>
    (renderer ??=
      loadRenderer?.() ??
      Promise.reject(new Error('No One document renderer configured')))
  const cached = new Map<string, { value: Promise<unknown>; expires: number }>()
  let nextCacheSweep = 0

  async function runLoader(file: string, props: LoaderProps, validate: boolean) {
    const exported = await modules.pages[file]?.()
    if (!exported?.loader) return undefined
    const loader = exported.loader
    const invoke = (props: LoaderProps) =>
      onLoaderDependency
        ? trackLoaderDependencies(
            (dependency) => onLoaderDependency(file, dependency),
            () => loader(props),
          )
        : loader(props)
    const loaderProps =
      validate && exported.__oneSearchSchemas?.length
        ? validateLoaderSearch(exported.__oneSearchSchemas, props)
        : props
    const restriction = exported.loaderCache?.(loaderProps.params, loaderProps.request)
    const key = typeof restriction === 'string' ? restriction : restriction?.key
    if (key === undefined) return invoke(loaderProps)
    const now = Date.now()
    if (now >= nextCacheSweep) {
      nextCacheSweep = now + 1000
      for (const [id, entry] of cached) if (entry.expires <= now) cached.delete(id)
    }
    const origin = loaderProps.request ? new URL(loaderProps.request.url).origin : ''
    const cacheKey = origin + '\0' + file + '\0' + key
    const previous = cached.get(cacheKey)
    if (previous && previous.expires > now) {
      try {
        const data = await previous.value
        if (!(data instanceof Response)) return data
      } catch (error) {
        if (!(error instanceof Response)) throw error
      }
      return invoke(loaderProps)
    }
    const value = Promise.resolve(invoke(loaderProps))
    const entry = { value, expires: Infinity }
    if (cached.size >= maxLoaderCacheEntries && !cached.has(cacheKey)) {
      const oldest = cached.keys().next().value
      if (oldest !== undefined) cached.delete(oldest)
    }
    cached.set(cacheKey, entry)
    value.then(
      (data) => {
        const ttl = typeof restriction === 'object' ? restriction.ttl : undefined
        if (!(data instanceof Response) && ttl && ttl > 0 && Number.isFinite(ttl))
          entry.expires = Date.now() + ttl
        else if (cached.get(cacheKey) === entry) cached.delete(cacheKey)
      },
      () => {
        if (cached.get(cacheKey) === entry) cached.delete(cacheKey)
      },
    )
    return value
  }

  async function runLoaderMatch(routeId: string, props: LoaderProps, validate: boolean) {
    const loaderData = await runLoader(routeId, props, validate)
    return { routeId, pathname: props.path, params: props.params, loaderData }
  }

  function withMiddleware(
    chain: readonly string[],
    request: Request,
    run: () => Promise<Response>,
  ) {
    if (!chain.length) return run()
    const context = {}
    async function dispatch(index: number): Promise<Response> {
      const entry = chain[index]
      if (!entry) return run()
      const middleware = (await modules.middlewares[entry]?.())?.default
      if (!middleware) throw new Error('Invalid middleware: ' + entry)
      let downstream: Promise<Response> | undefined
      const next = () => (downstream ??= dispatch(index + 1))
      return (await middleware({ request, context, next })) ?? next()
    }
    return dispatch(0)
  }

  async function respond(
    request: Request,
    env: WorkerContext['env'],
    executionCtx: WorkerContext['executionCtx'],
    readStaticHtml?: ReadStaticHtml,
    readStaticLoader?: ReadStaticLoader,
  ): Promise<Response | null> {
    const url = new URL(request.url)
    const { pathname } = url
    for (const { regex, destination, permanent } of redirects) {
      const result = regex.exec(pathname)
      if (!result) continue
      const target = destination.replace(
        /:(\w+)/g,
        (token, name) => result.groups?.[name] ?? token,
      )
      const relativeRedirect =
        destination.startsWith('/') && !destination.startsWith('//')
      const resolved = new URL(
        relativeRedirect ? target.replace(/^\/{2,}/, '/') : target,
        url,
      )
      if (relativeRedirect && resolved.origin !== url.origin) continue
      return Response.redirect(resolved, permanent ? 301 : 302)
    }
    const preload = preloadPattern.exec(pathname)
    if (preload) {
      const outputs = preload[1] ? info.cssPreloads : info.preloads
      return outputs[pathname]
        ? null
        : new Response('', {
            headers: { 'content-type': 'text/javascript' },
          })
    }
    const pageMethod = request.method === 'GET' || request.method === 'HEAD'
    const api = matchRoute(info.manifest.api, pathname, { encodedParams: true })
    if (api) {
      const response = await withMiddleware(api.route.middlewares, request, async () => {
        const exports = await modules.api[api.route.file]?.()
        const endpoint = exports?.[request.method] ?? exports?.default
        if (!endpoint) {
          const allowed = httpMethods.filter(
            (method) => typeof exports?.[method] === 'function',
          )
          return new Response(null, {
            status: 405,
            headers: { allow: allowed.join(', ') },
          })
        }
        const worker =
          env !== undefined || executionCtx !== undefined
            ? { env, executionCtx }
            : undefined
        return asResponse(await endpoint(request, { params: api.params, worker }))
      })
      return cacheResponse(response, 'no-store')
    }
    if (!pageMethod) return null
    const loaderRoute = parseLoaderRequest(url)
    const path = loaderRoute?.pathname ?? pathname
    if (!loaderRoute && assetPattern.test(path)) return null
    const query =
      !loaderRoute && url.search.includes(skewRecoveryQuery)
        ? url.search.slice(1).split('&')
        : []
    const cleanQuery = query.filter((part) => !part.startsWith(skewRecoveryQuery))
    const recovering = cleanQuery.length !== query.length
    if (recovering) url.search = cleanQuery.join('&')

    let active = matchRoute(pages, path, { encodedParams: true })
    const staticPath =
      active?.route.mode === 'ssg' && active.route.segments.at(-1)?.kind !== 'notFound'
        ? new URL(resolveStaticPagePath(active.route, active.params, true), url).pathname
        : undefined
    const missingStatic =
      staticPath !== undefined &&
      (readStaticLoader ||
        !loaderRoute ||
        active?.route.segments.some((segment) => 'optional' in segment)) &&
      !Object.hasOwn(info.routeMap, staticPath)
    const notFound =
      !active || active.route.segments.at(-1)?.kind === 'notFound' || missingStatic
    if (notFound) {
      const fallback = matchRoute(notFoundPages, path, { encodedParams: true })
      if (loaderRoute) {
        return loaderModule(
          { kind: 'error', status: 404, message: 'Not Found' },
          loaderRoute.native,
        )
      }
      if (!fallback) return null
      active = fallback
    }
    if (!active) return null
    const { route, params } = active
    // a public file replaces the page at its path, under the middleware that guards the page.
    // an html document stays with the page: an assets binding redirects it to its bare path
    const readFile =
      loaderRoute || path.endsWith('.html') ? undefined : publicFile?.(path, request, env)
    if (readFile) return withMiddleware(route.middlewares, request, readFile)
    const subdomain = url.hostname.split('.').slice(0, -2).join('.') || undefined
    let cleaned = request
    if (loaderRoute || recovering) {
      const pageUrl = new URL(url)
      pageUrl.pathname = path
      if (loaderRoute) pageUrl.search = loaderRoute.search
      cleaned = new Request(pageUrl, request)
    }
    const props: LoaderProps = {
      path,
      params,
      search: loaderRoute?.search ?? url.search,
      subdomain: /^\d+\.\d+\.\d+\.\d+$/.test(url.hostname) ? undefined : subdomain,
      request: route.mode === 'ssr' ? cleaned : undefined,
    }
    if (loaderRoute) {
      const pageUrl = new URL(cleaned.url)
      // middleware sees the error a loader threw, and the router the answer for it
      const errors = new Map<Response, unknown>()
      let failure: { error: unknown; response: Response } | undefined
      const response = await withMiddleware(route.middlewares, cleaned, async () => {
        if (staticPath !== undefined && readStaticLoader) {
          const pathname = loaderRequestPath({
            pathname: staticPath,
            cacheKey: info.constants.CACHE_KEY,
          })
          if (!Object.hasOwn(info.loaders, pathname))
            return loaderModule({ kind: 'data', data: undefined }, loaderRoute.native)
          return readStaticLoader(
            loaderRoute.native ? nativeLoaderFile(pathname) : pathname,
            request,
          )
        }
        const matches = await Promise.all(
          [...route.layouts, route].map(async ({ file }) => {
            try {
              return await runLoaderMatch(file, props, route.mode === 'ssr')
            } catch (error) {
              if (request.signal.aborted && error === request.signal.reason) throw error
              const answer = error instanceof Response ? error : internalError(error)
              if (answer !== error) errors.set(answer, error)
              return { routeId: file, pathname: path, params, loaderData: answer }
            }
          }),
        )
        const failed = matches.find(({ loaderData }) => loaderData instanceof Response)
        if (failed?.loaderData instanceof Response) {
          const layouts = matches
            .slice(0, -1)
            .filter(({ loaderData }) => !(loaderData instanceof Response))
          const answer = loaderResponse(
            failed.loaderData,
            pageUrl,
            loaderRoute.native,
            failed.routeId,
            layouts,
          )
          if (!errors.has(failed.loaderData)) return answer
          const error = errors.get(failed.loaderData)
          failure = { error, response: answer }
          throw error
        }
        return loaderModule(
          routeLoaderData(matches.pop()?.loaderData, matches),
          loaderRoute.native,
        )
      }).catch((error) => {
        if (error instanceof Response) return error
        if (failure && error === failure.error) return failure.response
        throw error
      })
      return loaderResponse(response, pageUrl, loaderRoute.native)
    }

    const status = notFound ? 404 : 200
    const headers = { 'content-type': 'text/html; charset=utf-8' }
    const response = await withMiddleware(route.middlewares, cleaned, async () => {
      const build = info.routeToBuildInfo[routeBuildKey(route)]
      const htmlPath =
        route.segments.at(-1)?.kind === 'notFound'
          ? info.routeMap[notFoundKey(route)]
          : staticPath === undefined
            ? (info.routeMap[path] ?? info.routeMap[build?.cleanPath])
            : info.routeMap[staticPath]
      if (htmlPath && readStaticHtml) {
        const asset = await readStaticHtml(htmlPath)
        if (asset) {
          const assetHeaders = new Headers(headers)
          for (const name of ['content-length', 'content-encoding', 'vary']) {
            const value = asset.headers.get(name)
            if (value !== null) assetHeaders.set(name, value)
          }
          return new Response(asset.body, { status, headers: assetHeaders })
        }
      }
      if (route.mode !== 'ssr' && route.mode !== 'spa')
        return new Response(null, { status: 404 })
      const layouts = route.layouts
      if (
        route.mode === 'spa' &&
        !layouts.some(({ mode }) => mode === 'ssg' || mode === 'ssr')
      ) {
        return new Response(null, { status: 404 })
      }
      const activeRenderer = await getRenderer()
      const files = layouts.map(({ file }) => file)
      if (route.mode === 'ssr') files.push(route.file)
      const matches = await Promise.all(
        files.map(async (file) => {
          const match = await runLoaderMatch(file, props, route.mode === 'ssr')
          if (match.loaderData instanceof Response) throw match.loaderData
          return match
        }),
      )
      const renderProps = {
        mode: route.mode === 'ssr' ? ('ssr' as const) : ('spa-shell' as const),
        notFound,
        path,
        loaderProps: props,
        loaderData: route.mode === 'ssr' ? matches.at(-1)?.loaderData : undefined,
        matches,
        bootstrapPreloads: info.bootstrapPreloads,
        preloads: build?.preloads,
        css: build?.css,
        cssContents:
          info.cssContentsByPath &&
          build?.css.map((css) => info.cssContentsByPath?.[css] ?? ''),
      }
      const html =
        route.mode === 'ssr' &&
        activeRenderer.renderStream &&
        !process.env.ONE_BUFFERED_SSR
          ? await activeRenderer.renderStream(renderProps)
          : await activeRenderer.render(renderProps)
      return new Response(html, { status, headers })
    })
    if (recovering) {
      setResponseHeaders((headers) => {
        headers.set('cache-control', 'no-store')
        for (const name of [
          'cdn-cache-control',
          'cloudflare-cdn-cache-control',
          'vercel-cdn-cache-control',
        ]) {
          if (headers.has(name) || response.headers.has(name))
            headers.set(name, 'no-store')
        }
      })
      return response
    }
    return cacheResponse(response, route.mode === 'ssr' ? 'no-cache' : staticCacheControl)
  }
  function handleRequest(
    request: Request,
    run: () => Promise<Response>,
  ): Promise<Response>
  function handleRequest(
    request: Request,
    run: () => Promise<Response | null>,
  ): Promise<Response | null>
  function handleRequest(request: Request, run: () => Promise<Response | null>) {
    return runWithRequestContext(async () => {
      try {
        if (getSetupPromise) await getSetupPromise()
        return await run()
      } catch (error) {
        if (error instanceof Response) return error
        if (request.signal.aborted && error === request.signal.reason)
          return new Response(null, { status: 499 })
        return internalError(error)
      }
    })
  }
  return {
    invalidate() {
      renderer = undefined
      cached.clear()
    },
    fetchWorker(request: Request, read: () => Promise<Response>) {
      if (!rootMiddleware.length) return read()
      return handleRequest(request, () => withMiddleware(rootMiddleware, request, read))
    },
    async fetch(
      request: Request,
      env?: WorkerContext['env'],
      context?: WorkerContext['executionCtx'],
      readStaticHtml?: ReadStaticHtml,
      readStaticLoader?: ReadStaticLoader,
    ) {
      const response = await handleRequest(request, () =>
        respond(request, env, context, readStaticHtml, readStaticLoader),
      )
      if (request.method !== 'HEAD' || !response?.body) return response
      await response.body.cancel()
      return new Response(null, {
        status: response.status,
        statusText: response.statusText,
        headers: response.headers,
      })
    },
  }
}

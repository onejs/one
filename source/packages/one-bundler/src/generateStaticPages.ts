import { mkdir, writeFile } from 'node:fs/promises'
import { availableParallelism } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { promisify } from 'node:util'
import { brotliCompress, constants } from 'node:zlib'
import { publicPath, type PageRoute } from '@one/route-manifest'
import {
  encodeReservedFilenameChars,
  loaderModuleSource,
  nativeLoaderFile,
  nativeLoaderSource,
  loaderRequestPath,
  routeLoaderData,
} from '@one/route-manifest/loaders'
import { bunExecutable, bunEnvironment } from './bunProcess'
import { generateSitemap, type SitemapOptions, type SitemapRoute } from './sitemap'
import { hasOnePath, hasStaticShell } from './spaDocument'
import { resolveStaticPagePath } from './staticPagePath'
import { routeBuildKey } from './webServerContract'
import type { LoaderProps, WebServerBuild, WebServerRenderer } from './webServerContract'
import type { RouteParams } from '@one/route-manifest/match'

type PageModule = {
  generateStaticParams?: () => unknown
  sitemap?: SitemapRoute['routeExport']
  loader?: (props: LoaderProps) => unknown
}

export type StaticArtifacts = Pick<WebServerBuild, 'loaders' | 'routeMap'> & {
  sitemap?: string
}

type StaticBuild = {
  assets: string
  info: WebServerBuild
  pages: Record<string, () => Promise<PageModule>>
  compressHtml: boolean
  // the app has native clients, which read each loader as JSON
  native: boolean
  // no server renders the layouts around an spa page
  shells: boolean
  createRenderer: () => WebServerRenderer | Promise<WebServerRenderer>
  runWithAsyncLocalContext: <T>(run: () => Promise<T>) => Promise<T>
}

type StaticPage = {
  route: PageRoute
  path: string
  params: RouteParams
  htmlPath: string
  loaderPath?: string
}

const compress = promisify(brotliCompress)

async function writeStaticFile(
  assets: string,
  path: string,
  contents: string | Uint8Array,
) {
  const file = join(assets, path)
  await mkdir(dirname(file), { recursive: true })
  await writeFile(file, contents)
}

async function renderStaticPages(options: StaticBuild, jobs: Iterable<StaticPage>) {
  const { assets, info, pages, compressHtml, createRenderer, runWithAsyncLocalContext } =
    options
  const { render } = await createRenderer()
  let writing: Promise<void> | undefined
  for (const job of jobs) {
    const { route, path, params, htmlPath, loaderPath } = job
    const buildInfo = info.routeToBuildInfo[routeBuildKey(route)]
    const files = route.layouts.map(({ file }) => file)
    if (route.mode === 'ssg') files.push(route.file)
    const rendering = runWithAsyncLocalContext(async () => {
      const loaderProps: LoaderProps = { path, params }
      const matches = await Promise.all(
        files.map(async (routeId) => {
          const module = await pages[routeId]?.()
          return {
            routeId,
            pathname: path,
            params,
            loaderData: await module?.loader?.(loaderProps),
          }
        }),
      )
      const loaderData = route.mode === 'ssg' ? matches.at(-1)?.loaderData : undefined
      const html = await render({
        mode: route.mode === 'ssg' ? 'ssg' : 'spa-shell',
        path,
        loaderProps,
        loaderData,
        matches,
        bootstrapPreloads: info.bootstrapPreloads,
        preloads: buildInfo.preloads,
        css: buildInfo.css,
        cssContents:
          info.cssContentsByPath &&
          buildInfo.css.map((path) => info.cssContentsByPath?.[path] ?? ''),
      })
      return { html, matches }
    })
    const [rendered, written] = await Promise.allSettled([rendering, writing])
    if (written.status === 'rejected') throw written.reason
    if (rendered.status === 'rejected') throw rendered.reason
    const { html, matches } = rendered.value
    const pageData = route.mode === 'ssg' ? matches.pop()?.loaderData : undefined
    const result = loaderPath && routeLoaderData(pageData, matches)
    writing = (async () => {
      await writeStaticFile(assets, htmlPath, html)
      if (compressHtml) {
        const encoded = await compress(html, {
          params: { [constants.BROTLI_PARAM_QUALITY]: 3 },
        })
        await writeStaticFile(assets, htmlPath + '.br', encoded)
      }
      if (loaderPath && result) {
        await writeStaticFile(assets, loaderPath, loaderModuleSource(result))
        if (options.native)
          await writeStaticFile(
            assets,
            nativeLoaderFile(loaderPath),
            nativeLoaderSource(result),
          )
      }
    })()
  }
  await writing
}

export async function renderStaticPagesInWorker(options: StaticBuild, jobs: unknown) {
  if (!Array.isArray(jobs)) throw new Error('invalid static page batch')
  await renderStaticPages(options, jobs)
}

export async function generateStaticPages(
  options: StaticBuild & {
    sitemap?: SitemapOptions
    concurrency?: number
    workerEntry?: URL
  },
) {
  const { assets, info, pages, workerEntry } = options
  const artifacts: StaticArtifacts = { loaders: {}, routeMap: {} }
  const outputs = new Set<string>()
  const sitemap: SitemapRoute[] = []
  const jobs: StaticPage[] = []
  function reserve(path: string) {
    if (outputs.has(path)) throw new Error(`duplicate static output: ${path}`)
    outputs.add(path)
  }
  const rendered = new Set<string>()
  for (const route of info.manifest.pages) {
    if (route.slot || route.intercept) continue
    const cleanPath = publicPath(route.segments)
    const variant = route.file + '\0' + cleanPath
    if (rendered.has(variant)) continue
    rendered.add(variant)
    const notFound = route.segments.at(-1)?.kind === 'notFound'
    const shell = options.shells && hasStaticShell(route) && hasOnePath(route)
    if (options.shells && hasStaticShell(route) && !shell)
      for (const { file } of route.layouts)
        if (typeof (await pages[file]?.())?.loader === 'function')
          throw new Error(
            `Static export cannot run the loader of ${file} for each path of ${route.file}. Use +ssg with generateStaticParams, or run one build and one serve.`,
          )
    const prerender = route.mode === 'ssg' || shell
    const index = options.sitemap && !notFound && !cleanPath.includes('_sitemap')
    if (!route.file || (!prerender && !index)) continue
    const page: PageModule = shell && !index ? {} : await pages[route.file]()
    const dynamic = route.segments.some((segment) => 'optional' in segment) && !notFound
    if (prerender && dynamic && !page.generateStaticParams) {
      throw new Error(`dynamic SSG route ${route.file} requires generateStaticParams`)
    }
    if (dynamic && !page.generateStaticParams) continue
    const hasLoader =
      prerender &&
      ((!shell && page.loader) ||
        (await Promise.all(route.layouts.map(({ file }) => pages[file]?.()))).some(
          (layout) => typeof layout?.loader === 'function',
        ))
    const paramsList = page.generateStaticParams
      ? await page.generateStaticParams()
      : [{}]
    if (!Array.isArray(paramsList)) {
      throw new Error(`generateStaticParams in ${route.file} must return an array`)
    }
    for (const params of paramsList) {
      if (typeof params !== 'object' || !params || Array.isArray(params)) {
        throw new Error(`invalid static params in ${route.file}`)
      }
      const entries = Object.entries(params).map(
        ([name, value]): [string, string | string[]] => {
          if (
            typeof value === 'string' ||
            (Array.isArray(value) &&
              value.every((part): part is string => typeof part === 'string'))
          ) {
            return [name, value]
          }
          throw new Error(`invalid static param "${name}" in ${route.file}`)
        },
      )
      const raw = Object.fromEntries(entries)
      const pathname = notFound ? cleanPath : resolveStaticPagePath(route, raw)
      const path = new URL(pathname, 'http://localhost').pathname
      if (path !== pathname && decodeURI(path) !== pathname) {
        throw new Error(`invalid static path "${pathname}" in ${route.file}`)
      }
      if (index) sitemap.push({ path, routeExport: page.sitemap })
      if (!prerender) continue
      const key = notFound
        ? cleanPath.replace(/\[([^\]]+)\]/g, ':$1')
        : path.replace(/\/$/, '') || '/'
      const htmlPath = encodeReservedFilenameChars(
        path.endsWith('/') ? `${path}index.html` : `${path}.html`,
      )
      reserve(htmlPath)
      if (options.compressHtml) reserve(htmlPath + '.br')
      artifacts.routeMap[key] = htmlPath
      if (path !== key && !notFound) artifacts.routeMap[path] = htmlPath
      let loaderPath: string | undefined
      if (hasLoader) {
        loaderPath = loaderRequestPath({
          pathname: path,
          cacheKey: info.constants.CACHE_KEY,
        })
        reserve(loaderPath)
        if (options.native) reserve(nativeLoaderFile(loaderPath))
        artifacts.loaders[loaderPath] = true
      }
      jobs.push({ route, path, params: raw, htmlPath, loaderPath })
    }
  }
  const availableCores =
    Number(process.env.TM_EXEC_CPU_CORES || process.env.CONTRAST_HEAVY_CPU_CORES) ||
    availableParallelism()
  let processLimit = 4
  if (workerEntry && jobs.length >= 128 && availableCores >= 12) {
    processLimit = jobs.length >= 192 && availableCores >= 16 ? 8 : 6
  }
  const concurrency = options.concurrency ?? Math.min(availableCores, processLimit)
  const count = Math.min(concurrency, jobs.length)
  if (workerEntry && count > 1) {
    const workers: Promise<void>[] = []
    const controller = new AbortController()
    // neighbouring pages share loaded modules but differ widely in cost from one
    // route to the next, so each process takes every count-th run of them.
    const run = 16
    const entry = fileURLToPath(workerEntry)
    try {
      for (let index = 0; index < count; index++) {
        const batch = jobs.filter((_, job) => Math.floor(job / run) % count === index)
        let completed = false
        const disconnected = Promise.withResolvers<void>()
        const worker = Bun.spawn([bunExecutable, entry], {
          env: bunEnvironment(),
          stdin: new Blob([JSON.stringify(batch)]),
          stdout: 'inherit',
          stderr: 'inherit',
          signal: controller.signal,
          killSignal: 'SIGKILL',
          ipc(message) {
            if (message === true) completed = true
          },
          onDisconnect: disconnected.resolve,
          windowsHide: true,
        })
        workers.push(
          Promise.all([worker.exited, disconnected.promise]).then(([code]) => {
            if (code !== 0 || !completed)
              throw new Error(
                `Static page worker exited before completing its batch (${code})`,
              )
          }),
        )
      }
      await Promise.all(workers)
    } finally {
      controller.abort()
      await Promise.allSettled(workers)
    }
  } else {
    const pending = jobs.values()
    await Promise.all(
      Array.from({ length: count }, () => renderStaticPages(options, pending)),
    )
  }
  if (options.sitemap) {
    artifacts.sitemap = '/sitemap.xml'
    reserve(artifacts.sitemap)
    await writeStaticFile(
      assets,
      artifacts.sitemap,
      generateSitemap(sitemap, options.sitemap),
    )
  }
  return artifacts
}

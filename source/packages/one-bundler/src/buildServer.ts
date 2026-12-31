import { execFile } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import {
  mkdir,
  mkdtemp,
  readFile,
  readdir,
  rename,
  rm,
  writeFile,
} from 'node:fs/promises'
import { builtinModules } from 'node:module'
import { availableParallelism } from 'node:os'
import { pathToFileURL } from 'node:url'
import { promisify } from 'node:util'
import { brotliCompress, constants } from 'node:zlib'
import { projectRouteKey } from '@one/route-manifest'
import { nativeLoaderFile } from '@one/route-manifest/loaders'
import { build } from 'bun'
import { createBunPlugin } from './bun'
import { bunExecutable, bunEnvironment } from './bunProcess'
import { environmentAliases } from './environmentAliases'
import { environmentGuard } from './environmentGuard'
import { frameworkModule } from './frameworkFiles'
import { hashedAssetDirectory } from './hashedAssets'
import { removeRetrying } from './hostFiles'
import {
  basename,
  dirname,
  extname,
  isAbsolute,
  join,
  relative,
  resolve,
} from './hostPaths'
import { imageData } from './imageData'
import { importMetaGlob } from './importMetaGlob'
import { loaderClient } from './loaderClient'
import { loaderSearchSchemas } from './loaderSearchSchemas'
import { parseSync } from './oxc'
import { postcssPlugin } from './postcss'
import { rawResource } from './rawResource'
import { createRouteDiscovery } from './routeDiscovery'
import { createServerFileUrls } from './serverFileUrls'
import { hasStaticShell, mapSpaDocuments, renderSpaDocument } from './spaDocument'
import { virtualNamespace } from './types'
import { createUrlResource, emitUrlAssets, urlAssetExtensions } from './urlResource'
import { userBunPlugins } from './userBunPlugins'
import { webAliases } from './webAliases'
import { createWebBackground, webWorkerFilePattern } from './webBackground'
import { createServerCss } from './webCss'
import { resolveWebRenderer } from './webEntry'
import { webEnvironment } from './webEnvironment'
import { webPlatform } from './webPlatform'
import { assetPattern } from './webServer'
import type { StaticArtifacts } from './generateStaticPages'
import type { OneProjectOptions, WebAppFlags } from './projectOptions'
import type { BuildEnvironment, CompilerPlugin, WebClientAssets } from './types'
import type { ProjectRoutes } from '@one/route-manifest/project'
import type { BuildConfig } from 'bun'

const compress = promisify(brotliCompress)

export async function buildServer(
  options: {
    root: string
    projectRoutes: ProjectRoutes
    outdir: string
    target: 'node' | 'bun' | 'workerd' | 'static'
    oneOptions: OneProjectOptions
    cacheKey: string
    client?: WebClientAssets
    flags?: WebAppFlags
    environment?: Record<string, string>
    publicDir?: string
    plugins?: readonly CompilerPlugin[]
    staticAssets?: { directory: string; reserved: ReadonlySet<string> }
    renderer?: string
    basePath?: string
  },
  background: ReturnType<typeof createWebBackground>,
) {
  const root = resolve(options.root)
  const { routerRoot } = options.projectRoutes
  const appDir = options.projectRoutes.directory
  const staticExport = options.target === 'static'
  const resources = createUrlResource(root, options.publicDir, options.basePath)
  const linkedFiles = createServerFileUrls()
  const environment = webEnvironment({
    ...options,
    target: 'ssr',
    mode: 'production',
    styleName: options.client?.styleNames?.get.bind(options.client.styleNames),
  })
  const discover = createRouteDiscovery({
    projectRoutes: options.projectRoutes,
    oneOptions: options.oneOptions,
    development: false,
    cacheKey: options.cacheKey,
    client: options.client,
  })
  const { renderPaths, info } = discover()
  if (!info.manifest.pages.length && !info.manifest.api.length)
    throw new Error(
      'No routes found. Add an index.tsx or a routes/ folder, or run one create <directory>.',
    )
  if (staticExport) {
    const serverRoute = info.manifest.pages.find(
      ({ mode, layouts }) =>
        mode === 'ssr' || (mode === 'spa' && layouts.some(({ mode }) => mode === 'ssr')),
    )
    if (serverRoute)
      throw new Error(
        `Static export cannot serve ${serverRoute.file}. Use +ssg for a prerendered page or run one build and one serve.`,
      )
    if (info.manifest.api.length || info.manifest.middleware.length)
      throw new Error('static export cannot serve API routes or middleware')
  }
  const sitemap = options.oneOptions.web?.sitemap
  const needsRenderer =
    !!(options.staticAssets && sitemap) ||
    info.manifest.pages.some(
      ({ mode, layouts }) =>
        mode !== 'spa' || layouts.some(({ mode }) => mode === 'ssr' || mode === 'ssg'),
    )
  const aliases = environmentAliases(root, options.oneOptions.alias)
  const platformFiles = webPlatform(
    root,
    options.oneOptions.config?.tsConfigPaths !== false,
  )
  const virtualEntry = 'one-server-entry'
  let pagePaths = renderPaths
  if (!needsRenderer) {
    pagePaths = [
      ...new Set(
        info.manifest.pages.flatMap(({ file, layouts }) => [
          ...layouts.map((layout) => layout.file),
          file,
        ]),
      ),
    ]
    if (
      !options.plugins?.length &&
      !options.oneOptions.bun?.plugins?.length &&
      !options.oneOptions.ssr?.external?.length
    ) {
      const context: BuildEnvironment = {
        name: options.target,
        consumer: 'server',
        mode: 'production',
        platform: 'web',
      }
      const candidates = await Promise.all(
        pagePaths.map(async (file) => {
          const id = resolve(appDir, file)
          const importer = `${virtualNamespace}:${virtualEntry}`
          if (aliases.resolve?.(id, importer, context, 'dynamic-import')) return file
          const variant = platformFiles.resolve?.(id, importer, context, 'dynamic-import')
          const path = variant?.kind === 'file' ? variant.path : id
          const source = await readFile(path, 'utf8')
          const { program, errors, module } = parseSync(path, source)
          // mixed modules can expose additional exports through commonjs.
          if (
            errors.length ||
            program.sourceType !== 'module' ||
            /\b(?:module|exports|eval)\b|\\u/.test(source)
          ) {
            return file
          }
          const entries = module.staticExports.flatMap(({ entries }) =>
            entries.filter(({ isType }) => !isType),
          )
          if (
            !entries.length ||
            entries.some(
              ({ exportName, importName }) =>
                exportName.name === 'loader' || importName.kind === 'AllButDefault',
            )
          ) {
            return file
          }
        }),
      )
      pagePaths = candidates.filter((file) => file !== undefined)
    }
  }
  const importMap = (entries: readonly (readonly [string, string])[]) =>
    entries
      .map(
        ([key, path]) =>
          `${JSON.stringify(key)}:()=>import(${JSON.stringify(resolve(appDir, path))})`,
      )
      .join(',')
  const api: [string, string][] = info.manifest.api.map(({ file }) => [file, file])
  const middlewares: [string, string][] = info.manifest.middleware.map((file) => [
    file,
    file,
  ])
  const setup = options.oneOptions.setupFile
  const serverSetup = typeof setup === 'string' ? setup : setup?.server
  const setupPromise = serverSetup
    ? `()=>import(${JSON.stringify(resolve(root, serverSetup))})`
    : 'undefined'
  const renderer = resolveWebRenderer(root, options.renderer)
  const appEntry = (paths: string[], pages: string[]) => {
    const routes: [string, string][] = paths.map((path) => [
      projectRouteKey(routerRoot, path),
      path,
    ])
    const rendererEntry = needsRenderer
      ? `import {createServerApp as createRenderer} from ${JSON.stringify(renderer)};
const routes={${importMap(routes)}};
const createServerApp=()=>createRenderer({routes,manifest:info.manifest,cacheKey:info.constants.CACHE_KEY,routerRoot:${JSON.stringify(routerRoot)},flags:${JSON.stringify(options.flags)},linking:${JSON.stringify(options.oneOptions.router?.linking)},getSetupPromise});`
      : ''
    return `${rendererEntry}
const pages={${importMap(pages.map((path) => [path, path]))}};
const getSetupPromise=${setupPromise};
`
  }
  let entry: string
  const generatedEntry: CompilerPlugin = {
    name: 'one:server-entry',
    resolve(specifier) {
      if (specifier === `virtual:${virtualEntry}`)
        return { kind: 'virtual', id: virtualEntry }
    },
    load: {
      filter: /^one-server-entry$/,
      run() {
        return { contents: entry, loader: 'js' }
      },
    },
  }
  const plugins = [
    generatedEntry,
    ...(options.plugins ?? []),
    aliases,
    loaderClient(root, routerRoot, options.oneOptions.alias, platformFiles),
    background.plugin,
    createServerCss(),
    postcssPlugin(root, 'production'),
    loaderSearchSchemas(root, routerRoot, () => info.manifest),
    environmentGuard(options.oneOptions.environmentGuards),
    imageData(root, options.publicDir ?? 'public', options.basePath),
    importMetaGlob(root, options.oneOptions.config?.tsConfigPaths !== false),
    rawResource(root, options.publicDir),
    linkedFiles.plugin,
    resources.plugin,
    webAliases(renderer),
    platformFiles,
    ...environment.plugins,
  ]
  const buildOptions: BuildConfig = {
    conditions: options.oneOptions.bun?.conditions,
    entrypoints: [`virtual:${virtualEntry}`],
    naming: { entry: 'entry-[hash].mjs', chunk: 'chunk-[hash].mjs' },
    format: 'esm',
    define: { __DEV__: 'false', ...environment.define },
    env: 'disable',
    external: [...(options.oneOptions.ssr?.external ?? [])],
  }
  const workerExternals = new Set(buildOptions.external)
  const nonNodeBuiltins = new Set(['bun', 'undici', 'wasi', 'ws'])
  const bareNodeBuiltins = new Set(
    builtinModules.filter(
      (name) =>
        !name.startsWith('node:') &&
        !name.startsWith('bun:') &&
        !name.startsWith('_') &&
        !nonNodeBuiltins.has(name),
    ),
  )
  const workerCjsBuiltinPrefix = 'one-worker-cjs-builtin:'
  const workerExternalPlugin: CompilerPlugin = {
    name: 'one:worker-externals',
    resolve(specifier, _importer, _environment, kind) {
      const nodeSpecifier = specifier.startsWith('node:')
        ? specifier
        : bareNodeBuiltins.has(specifier)
          ? `node:${specifier}`
          : undefined
      if (nodeSpecifier) {
        // target:'browser' lowers CJS require('path') on external builtins into
        // __require('node:path'), which throws in workerd ESM. bridge require()
        // through a static ESM default import so workerd nodejs_compat resolves
        // it cleanly at module load time.
        if (kind === 'require') {
          return { kind: 'virtual', id: `${workerCjsBuiltinPrefix}${nodeSpecifier}` }
        }
        return { kind: 'file', path: nodeSpecifier, external: true }
      }
      if (workerExternals.has(specifier))
        return { kind: 'file', path: specifier, external: true }
    },
    load: {
      filter: /^one-worker-cjs-builtin:/,
      run(id, _environment, kind) {
        if (kind !== 'virtual') return
        const target = id.slice(workerCjsBuiltinPrefix.length)
        return {
          loader: 'js',
          contents: `import mod from ${JSON.stringify(target)}; module.exports = mod;`,
        }
      },
    },
  }
  // bun's browser loader emits a url; wrangler needs the module import.
  const workerWasmPrefix = 'one-worker-wasm:'
  const workerWasmPlugin: CompilerPlugin = {
    name: 'one:worker-wasm',
    resolve(specifier) {
      if (specifier.startsWith(workerWasmPrefix))
        return {
          kind: 'file',
          path: `./${specifier.slice(workerWasmPrefix.length)}`,
          external: true,
        }
    },
    load: {
      filter: /\.wasm$/,
      run(path, _environment, kind) {
        if (kind !== 'file') return
        const bytes = readFileSync(path)
        // split-worker builds preserve external modules under ./assets/.
        const assetPath = `assets/wasm-${createHash('sha256').update(bytes).digest('hex')}.wasm`
        linkedFiles.assets.set(`/${assetPath}`, new Blob([bytes]))
        return {
          contents: `import wasm from ${JSON.stringify(workerWasmPrefix + assetPath)};export default wasm`,
          loader: 'js',
          watchFiles: [path],
        }
      },
    },
  }
  const makeHost = async (target: Exclude<typeof options.target, 'static'>) =>
    createBunPlugin(
      [
        ...(await userBunPlugins(
          options.oneOptions.bun?.plugins,
          root,
          target === 'workerd' ? 'browser' : target,
          'production',
        )),
        ...(target === 'workerd' ? [workerExternalPlugin, workerWasmPlugin] : []),
        ...plugins,
      ],
      {
        name: target,
        consumer: 'server',
        mode: 'production',
        platform: 'web',
      },
    )
  const staticPaths = new Set<string>()
  const loaderPaths = new Set<string>()
  const compressedPaths = new Set<string>()
  const compressHtml = !staticExport && options.target !== 'workerd'
  // native clients read each static loader from a JSON twin
  const native = options.oneOptions.native !== false
  const localFile = (file: string) => JSON.stringify(frameworkModule(file))
  const spaHtml = new Map<string, string>()
  const client = options.client
  if (options.staticAssets && client) {
    const { directory, reserved } = options.staticAssets
    const documents: NonNullable<Parameters<typeof mapSpaDocuments>[1]> = new Map()
    mapSpaDocuments(info, documents, staticExport)
    const written = await Promise.allSettled(
      Array.from(documents, async ([path, route]) => {
        const output = join(directory, path)
        if (reserved.has(output))
          throw new Error(`SPA document collides with generated asset: ${output}`)
        const html = renderSpaDocument(
          client,
          route,
          options.oneOptions.web?.skewProtection !== false,
          options.cacheKey,
        )
        staticPaths.add(output)
        if (compressHtml) spaHtml.set(output, html)
        await mkdir(dirname(output), { recursive: true })
        await writeFile(output, html)
      }),
    )
    for (const result of written) {
      if (result.status === 'rejected') throw result.reason
    }
  }
  if (
    options.staticAssets &&
    (sitemap ||
      info.manifest.pages.some(
        (route) => route.mode === 'ssg' || (staticExport && hasStaticShell(route)),
      ))
  ) {
    const { directory, reserved } = options.staticAssets
    const configuredConcurrency =
      process.env.ONE_BUILD_CONCURRENCY ?? options.oneOptions.build?.concurrency
    const concurrency =
      configuredConcurrency === undefined ? undefined : Number(configuredConcurrency)
    if (concurrency !== undefined && (!Number.isInteger(concurrency) || concurrency < 1))
      throw new Error('build.concurrency must be a positive integer')
    const workers =
      process.env.ONE_BUILD_WORKERS === '0'
        ? false
        : process.env.ONE_BUILD_WORKERS === '1' ||
          options.oneOptions.build?.workers !== false
    await mkdir(directory, { recursive: true })
    const scratch = await mkdtemp(join(directory, '.one-static-'))
    try {
      const generator = frameworkModule('packages/one-bundler/src/generateStaticPages')
      const sitemapOption = sitemap
        ? JSON.stringify(sitemap === true ? {} : sitemap)
        : 'undefined'
      entry = `${appEntry(renderPaths, pagePaths)}
import {readFile,writeFile} from 'node:fs/promises';
import {join} from 'node:path';
import {generateStaticPages,renderStaticPagesInWorker} from ${JSON.stringify(generator)};
import {runWithResponseHeaders} from ${localFile('packages/one-bundler/src/requestContext')};
const worker=process.connected;
if(worker)process.once('disconnect',()=>process.exit(1));
const jobs=worker?await Bun.stdin.json():undefined;
const info=JSON.parse(await readFile(join(import.meta.dir,'build-info.json'),'utf8'));
const options={assets:join(import.meta.dir,'assets'),info,pages,compressHtml:${compressHtml},native:${native},shells:${staticExport},createRenderer:createServerApp,runWithAsyncLocalContext:runWithResponseHeaders};
${serverSetup ? 'await getSetupPromise();' : ''}
if(worker){
  await renderStaticPagesInWorker(options,jobs);
  await new Promise((resolve,reject)=>process.send(true,error=>error?reject(error):resolve()));
}else{
  const artifacts=await generateStaticPages({...options,sitemap:${sitemapOption},concurrency:${concurrency},workerEntry:${workers ? 'new URL(import.meta.url)' : 'undefined'}});
  await writeFile(join(import.meta.dir,'manifest.json'),JSON.stringify(artifacts));
}
process.exit(0);`
      const prerenderHost = await makeHost('bun')
      const prerender = await build({
        ...buildOptions,
        outdir: scratch,
        target: 'bun',
        plugins: [prerenderHost.plugin],
      })
      if (!prerender.success)
        throw new AggregateError(prerender.logs, 'static generation build failed')
      const prerenderEntry = prerender.outputs.find(
        (output) => output.kind === 'entry-point',
      )
      if (!prerenderEntry)
        throw new Error('static generation build did not emit an entry')
      await background.assertLinked(prerender.outputs)
      // server-only modules (such as markdown loaders) are tree-shaken out of the
      // client build, so emit any extracted style() rules missing from client CSS.
      const serverStyleCode = environment.oneStyles.stylesheet(options.client?.styleNames)
      if (serverStyleCode) {
        const serverStyleHash = createHash('sha256')
          .update(serverStyleCode)
          .digest('hex')
          .slice(0, 12)
        const serverStyleAsset = `/${hashedAssetDirectory}/one-server-style-${serverStyleHash}.css`
        const serverStyleHref = (options.basePath ?? '') + serverStyleAsset
        resources.assets.set(
          serverStyleAsset,
          new Blob([serverStyleCode], { type: 'text/css' }),
        )
        for (const buildInfo of Object.values(info.routeToBuildInfo)) {
          if (!buildInfo.css.includes(serverStyleHref)) {
            buildInfo.css.push(serverStyleHref)
          }
        }
        if (info.cssContentsByPath) {
          info.cssContentsByPath[serverStyleHref] = serverStyleCode
        }
      }
      await writeFile(join(scratch, 'build-info.json'), JSON.stringify(info))
      await emitUrlAssets(
        scratch,
        linkedFiles.assets,
        new Set(prerender.outputs.map(({ path }) => path)),
      )
      linkedFiles.assets.clear()
      await promisify(execFile)(bunExecutable, ['--no-env-file', prerenderEntry.path], {
        cwd: root,
        env: bunEnvironment({ ...environment.files, ...process.env }),
      })
      const artifacts: StaticArtifacts = JSON.parse(
        await readFile(join(scratch, 'manifest.json'), 'utf8'),
      )
      const loaders = Object.keys(artifacts.loaders).flatMap((path) =>
        native ? [path, nativeLoaderFile(path)] : [path],
      )
      const paths = new Set([
        ...Object.values(artifacts.routeMap),
        ...loaders,
        ...(artifacts.sitemap ? [artifacts.sitemap] : []),
      ])
      if (compressHtml) {
        for (const path of Object.values(artifacts.routeMap)) {
          compressedPaths.add(path)
          paths.add(path + '.br')
        }
      }
      for (const path of paths) {
        const destination = join(directory, path)
        if (reserved.has(destination) || staticPaths.has(destination))
          throw new Error(`static output collides with generated asset: ${destination}`)
        staticPaths.add(destination)
      }
      for (const path of paths) {
        const destination = join(directory, path)
        await mkdir(dirname(destination), { recursive: true })
        await rename(join(scratch, 'assets', path), destination)
      }
      Object.assign(info.loaders, artifacts.loaders)
      Object.assign(info.routeMap, artifacts.routeMap)
      for (const path of loaders) loaderPaths.add(join(directory, path))
    } finally {
      await removeRetrying(scratch, { recursive: true, force: true })
    }
  }
  if (options.target === 'static') {
    return {
      result: undefined,
      urlAssets: resources.assets,
      staticPaths,
      loaderPaths,
      manifest: info.manifest,
      routeMap: info.routeMap,
    }
  }
  const publicFiles = (
    await readdir(resolve(root, options.publicDir ?? 'public'), {
      recursive: true,
      withFileTypes: true,
    }).catch((error: NodeJS.ErrnoException) => {
      if (error.code === 'ENOENT') return []
      throw error
    })
  ).filter((entry) => !entry.isDirectory())
  // the server reads these ahead of a page at the same path
  const publicPaths = publicFiles
    .map(({ parentPath, name }) => {
      const url = new URL('https://one.local')
      const path = relative(
        resolve(root, options.publicDir ?? 'public'),
        join(parentPath, name),
      )
      url.pathname = path.replaceAll('%', '%25')
      return url.pathname
    })
    .filter((pathname) => !assetPattern.test(pathname))
    .sort()
  const fileAssets = options.target !== 'workerd' && options.staticAssets
  let fileAssetsEntry = ''
  let compressAssets: (() => Promise<unknown>) | undefined
  if (fileAssets) {
    const deploy = options.oneOptions.web?.deploy
    const platform = typeof deploy === 'string' ? deploy : deploy?.target
    const assetPath = (input: string) => '/' + relative(fileAssets.directory, input)
    // what a document loads before its first input compresses tightest, and first,
    // so its slower encodings overlap the server bundle
    const base = options.basePath ?? ''
    const documentScripts = client
      ? [
          client.entry,
          ...(client.entryPreloads ?? []),
          ...Object.values(client.bootstrapPreloads ?? {}).flat(),
          ...Object.values(client.routePreloads ?? {}).flat(),
        ]
      : []
    const startup = new Set(
      [
        ...Object.values(client?.routeDocumentCss ?? {}),
        ...documentScripts,
        ...documentScripts.flatMap((href) => client?.staticPreloads?.get(href) ?? []),
      ].map((href) => href.slice(base.length)),
    )
    const files = [...spaHtml.keys()]
    if (platform !== 'vercel') {
      // from 256 bytes, the savings on code and model data outweigh the two extra headers
      files.push(
        ...[...fileAssets.reserved]
          .filter(
            (path) =>
              /\.(?:m?js|css|wasm|glb|gltf)$/i.test(path) && Bun.file(path).size >= 256,
          )
          .sort(
            (a, b) =>
              Number(startup.has(assetPath(b))) - Number(startup.has(assetPath(a))),
          ),
      )
    }
    for (const input of files) {
      const output = input + '.br'
      if (fileAssets.reserved.has(output) || staticPaths.has(output))
        throw new Error(`compressed asset collides with generated output: ${output}`)
      staticPaths.add(output)
      compressedPaths.add(assetPath(input))
    }
    // the encoded copies are written beside the server bundle below
    const brotliCores = Math.min(
      16,
      Number(process.env.TM_EXEC_CPU_CORES || process.env.CONTRAST_HEAVY_CPU_CORES) ||
        availableParallelism(),
    )
    compressAssets = () => {
      let next = 0
      return Promise.all(
        Array.from({ length: Math.min(brotliCores, files.length) }, async () => {
          for (let input = files[next++]; input; input = files[next++]) {
            const html = spaHtml.get(input)
            const bytes = html ?? (await readFile(input))
            // past 64 KiB, quality 11 takes over twice quality 10's time for ~2% fewer bytes
            const large = bytes.length >= 64 * 1024
            const quality =
              html !== undefined
                ? 11
                : startup.has(assetPath(input))
                  ? large
                    ? 10
                    : 11
                  : large && /\.m?js$/.test(input)
                    ? 8
                    : 5
            const encoded = await compress(bytes, {
              params: {
                [constants.BROTLI_PARAM_QUALITY]: quality,
              },
            })
            await writeFile(input + '.br', encoded)
          }
        }),
      )
    }
    // the server may run on node, so content types come from the build: the client output
    // here now, plus the public files, url assets and version.json written after this
    const extensions = new Set([...urlAssetExtensions, '.json'])
    for (const name of [
      ...(await readdir(fileAssets.directory, { recursive: true })),
      ...publicFiles.map(({ name }) => name),
    ])
      extensions.add(extname(name).toLowerCase())
    extensions.delete('')
    // json and module scripts always decode as utf-8, so a charset only adds bytes
    const types = Object.fromEntries(
      [...extensions].sort().map((extension) => {
        const type = Bun.file(`asset${extension}`).type
        return [
          extension,
          /^\.(?:m?js|json)$/.test(extension) ? type.split(';', 1)[0] : type,
        ]
      }),
    )
    const assetModule = frameworkModule('packages/one-bundler/src/fileAssets')
    const directory = relative(options.outdir, fileAssets.directory)
    const assetUrl = isAbsolute(directory)
      ? pathToFileURL(directory).href
      : `./${directory.split('/').map(encodeURIComponent).join('/')}/`
    fileAssetsEntry = `import {createFileAssets,selectEncoding} from ${JSON.stringify(assetModule)};
export {selectEncoding};
const fileAssets=createFileAssets(new URL(${JSON.stringify(assetUrl)},import.meta.url),new Set(${JSON.stringify([...compressedPaths].sort())}),${JSON.stringify(types)});`
  }
  const serveStaticLoaders = options.target === 'workerd' && Boolean(options.staticAssets)
  let runtimePaths = renderPaths
  if (serveStaticLoaders) {
    const runtimeFiles = new Set<string>()
    if (info.manifest.document) runtimeFiles.add(info.manifest.document)
    for (const route of info.manifest.pages) {
      if (route.mode === 'ssg' && !route.slot && !route.intercept) continue
      runtimeFiles.add(route.file)
      for (const layout of route.layouts) runtimeFiles.add(layout.file)
    }
    runtimePaths = renderPaths.filter((file) => runtimeFiles.has(file))
    pagePaths = pagePaths.filter((file) => runtimeFiles.has(file))
  }
  const workerAssetPaths: Record<string, string> = {}
  const browserWorkerPaths: string[] = []
  if (options.staticAssets) {
    const { directory, reserved } = options.staticAssets
    for (const file of reserved) {
      const segments = relative(directory, file).split('/')
      if (segments[0] === 'assets' && webWorkerFilePattern.test(segments.at(-1) ?? '')) {
        browserWorkerPaths.push('/' + segments.join('/'))
      }
      if (options.target !== 'workerd') continue
      const path = new URL('/' + segments.join('/'), 'https://one.local').pathname
      const encoded = '/' + segments.map(encodeURIComponent).join('/')
      if (path !== encoded) workerAssetPaths[path] = encoded
    }
  }
  const canonicalAssetRequest = Object.keys(workerAssetPaths).length
    ? `const url=new URL(request.url);
    const pathname=encodedAssets[url.pathname];
    if(pathname){url.pathname=pathname;assetRequest=new Request(url,request)}`
    : ''
  const readLoaderAsset =
    serveStaticLoaders || Object.keys(info.loaders).length
      ? `const readLoaderAsset=(pathname,request)=>{
    const url=new URL(request.url);
    const path=assetPath(pathname);
    if(path===url.pathname)return assets.fetch(request);
    url.pathname=path;
    return assets.fetch(new Request(url,request));
  };`
      : ''
  const loaderRequestImport = readLoaderAsset
    ? `import {parseLoaderRequest} from ${localFile('packages/one-route-manifest/src/loaders')};`
    : ''
  // a 404 without cache-control is cacheable, and webkit keeps one for a module
  // script even across reloads, so a page that loaded while a deploy was rolling out
  // could never fetch the chunk once it exists. missing files are never cached
  entry = `${appEntry(runtimePaths, pagePaths)}
import {createWebServer} from ${localFile('packages/one-bundler/src/webServer')};
${loaderRequestImport}
${fileAssetsEntry}
const info=${JSON.stringify(info)};
const publicFiles=new Set(${JSON.stringify(publicPaths)});
${canonicalAssetRequest ? `const encodedAssets=${JSON.stringify(workerAssetPaths)};` : ''}
${
  browserWorkerPaths.length
    ? `const browserWorkers=new Set(${JSON.stringify(browserWorkerPaths)});
const isBrowserWorker=(pathname)=>{try{const decoded=decodeURIComponent(pathname);if(decoded.includes('\\0'))return false;const parts=[];for(const seg of decoded.split('/')){if(!seg||seg==='.')continue;if(seg==='..')parts.pop();else parts.push(seg);}return browserWorkers.has('/'+parts.join('/'));}catch{return false;}};`
    : ''
}
const modules={pages,api:{${importMap(api)}},middlewares:{${importMap(middlewares)}}};
// generated filenames keep URL escapes and reserved characters as literal bytes on
// disk, and the asset binding redirects any path that is not its component-encoded form
const assetPath=(path)=>path.split('/').map(encodeURIComponent).join('/');
const handler=createWebServer(info,modules,${needsRenderer ? 'async()=>createServerApp()' : 'undefined'},getSetupPromise,undefined,(pathname,request,env)=>{
  const assets=env?.ASSETS${fileAssets ? '??fileAssets' : ''};
  // middleware sets headers on the answer, and those an assets binding returns are read-only
  if(assets&&publicFiles.has(pathname))return async()=>{const file=await assets.fetch(request);return new Response(file.body,file)};
});
export default {async fetch(request,env,ctx){
  const assets=env?.ASSETS${fileAssets ? '??fileAssets' : ''};
  ${readLoaderAsset}
  const readHtml=assets?async(path)=>{
    const response=await (${
      fileAssets ? 'assets===fileAssets?fileAssets.fetch(request,path):' : ''
    }assets.fetch(new Request(new URL(assetPath(path),request.url),{method:request.method})));
    if(response.ok)return response;
    await response.body?.cancel();
    return null;
  }:undefined;
  const response=await handler.fetch(request,env,ctx,readHtml${readLoaderAsset ? ',assets?readLoaderAsset:undefined' : ''});
  if(response&&(response.status!==404${readLoaderAsset ? '||parseLoaderRequest(new URL(request.url))' : ''}))return response;
  if(assets&&(request.method==='GET'||request.method==='HEAD')&&!request.bodyUsed){
    let assetRequest=request;
    ${canonicalAssetRequest}
    const asset=await ${browserWorkerPaths.length ? `(isBrowserWorker(new URL(request.url).pathname)?handler.fetchWorker(request,()=>assets.fetch(assetRequest)):assets.fetch(assetRequest))` : 'assets.fetch(assetRequest)'};
    if(asset.status!==404){
      await response?.body?.cancel();
      return asset;
    }
    await asset.body?.cancel();
  }
  return response??new Response('Not Found',{status:404,headers:{'cache-control':'no-store'}});
}};`
  const host = await makeHost(options.target)
  const [result] = await Promise.all([
    build({
      ...buildOptions,
      outdir: resolve(options.outdir),
      target: options.target === 'workerd' ? 'browser' : options.target,
      conditions:
        options.target === 'workerd'
          ? ['workerd', ...(options.oneOptions.bun?.conditions ?? [])]
          : buildOptions.conditions,
      splitting: true,
      naming: {
        // wrangler's no_bundle rules collect dashed .js modules at the worker root.
        entry: options.target === 'workerd' ? 'entry-[hash].js' : 'entry-[hash].mjs',
        chunk: options.target === 'workerd' ? 'chunk-[hash].js' : 'chunk-[hash].mjs',
      },
      minify: options.target === 'workerd',
      external:
        options.target === 'workerd'
          ? [
              'node:*',
              ...(buildOptions.external ?? []).filter((specifier) =>
                specifier.includes('*'),
              ),
            ]
          : buildOptions.external,
      plugins: [host.plugin],
    }),
    compressAssets?.(),
  ])
  if (result.success) {
    await background.assertLinked(result.outputs)
    const serverEntry = result.outputs.find((output) => output.kind === 'entry-point')
    if (!serverEntry) throw new Error('server build did not emit an entry')
    const entrySpecifier = JSON.stringify(`./${basename(serverEntry.path)}`)
    await Promise.all([
      writeFile(
        join(resolve(options.outdir), 'server.mjs'),
        `export * from ${entrySpecifier}\nexport { default } from ${entrySpecifier}\n`,
      ),
      ...result.outputs
        .filter((output) => output.type.startsWith('text/css'))
        .map((output) => rm(output.path, { force: true })),
    ])
    await emitUrlAssets(
      options.outdir,
      linkedFiles.assets,
      new Set(result.outputs.map(({ path }) => path)),
    )
  }
  return {
    result,
    urlAssets: resources.assets,
    staticPaths,
    loaderPaths,
    manifest: info.manifest,
    routeMap: info.routeMap,
  }
}

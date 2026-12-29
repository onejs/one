import { build } from 'bun'
import { createBunPlugin, type FileResolutions } from './bun'
import { writeClientAssets } from './clientAssets'
import { clientTreeShake } from './clientTreeShake'
import { webSchemeColors } from './cssSyntax'
import { environmentAliases } from './environmentAliases'
import { environmentGuard } from './environmentGuard'
import { assetHash, hashedAssetDirectory } from './hashedAssets'
import { resolve } from './hostPaths'
import { imageData } from './imageData'
import { importMetaGlob } from './importMetaGlob'
import { loaderClient } from './loaderClient'
import { mapMaybePromise } from './maybePromise'
import { postcssPlugin } from './postcss'
import { rawResource } from './rawResource'
import { SourceEdits } from './sourceEdits'
import { applySourceEdits } from './sourceSyntax'
import { createPathsMatcher, getTsconfig } from './tsconfigPaths'
import { createUrlResource, emitUrlAssets } from './urlResource'
import { userBunPlugins } from './userBunPlugins'
import { oneJsxRuntimeSpecifiers, webAliases } from './webAliases'
import { createWebBackground } from './webBackground'
import { createWebEntry } from './webEntry'
import { webEnvironment } from './webEnvironment'
import { webPlatform } from './webPlatform'
import type { OneProjectOptions, WebAppFlags } from './projectOptions'
import type { CompilerPlugin, LoadedModule } from './types'
import type { ProjectRoutes } from '@one/route-manifest/project'
import type { BuildConfig } from 'bun'

export async function buildClient(
  options: {
    root: string
    projectRoutes: ProjectRoutes
    outdir: string
    oneOptions: OneProjectOptions
    cacheKey: string
    keepComponentNames?: boolean
    sourcemap?: boolean
    flags?: WebAppFlags
    environment?: Record<string, string>
    publicDir?: string
    plugins?: readonly CompilerPlugin[]
    renderer?: string
    headlessRuntime?: string
    basePath?: string
  },
  background = createWebBackground({
    root: resolve(options.root),
    development: false,
    basePath: options.basePath,
  }),
) {
  const root = resolve(options.root)
  const outdir = resolve(options.outdir)
  const { routerRoot } = options.projectRoutes
  const resources = createUrlResource(root, options.publicDir, options.basePath)
  const styleNames = new Map<string, string>()
  const compiledModules = new Map<string, LoadedModule>()
  const styleNamePrefix = '__one_compiled_style_'
  let collectingStyleNames = true
  let linkedWorkers = false
  const environment = webEnvironment({
    ...options,
    target: 'client',
    mode: 'production',
    styleName(name) {
      return collectingStyleNames ? styleNamePrefix + name : styleNames.get(name)
    },
  })
  const entry = await createWebEntry({
    root,
    projectRoutes: options.projectRoutes,
    oneOptions: options.oneOptions,
    development: false,
    cacheKey: options.cacheKey,
    flags: options.flags,
    renderer: options.renderer,
    headlessRuntime: options.headlessRuntime,
    registerWorker: background.register,
  })
  const userPlugins = await userBunPlugins(
    options.oneOptions.bun?.plugins,
    root,
    'browser',
    'production',
  )
  const aliases = options.oneOptions.alias
  const tsConfigPaths = options.oneOptions.config?.tsConfigPaths !== false
  const platformFiles = webPlatform(root, tsConfigPaths)
  const tsconfig = tsConfigPaths && getTsconfig(root)
  const matchPath = tsconfig ? createPathsMatcher(tsconfig) : undefined
  const customizedImport = (request: string) =>
    Boolean(
      (aliases?.client && Object.hasOwn(aliases.client, request)) ||
      (aliases?.web && Object.hasOwn(aliases.web, request)) ||
      matchPath?.(request).length,
    ) ||
    userPlugins.some(
      (plugin) => plugin.matchesResolve?.(request) || plugin.load?.filter.test(request),
    )
  const plugins = [
    entry.plugin,
    ...userPlugins,
    ...(options.plugins ?? []),
    environmentAliases(root, options.oneOptions.alias),
    loaderClient(root, routerRoot, options.oneOptions.alias, platformFiles),
    clientTreeShake(root, routerRoot),
    background.plugin,
    environmentGuard(options.oneOptions.environmentGuards),
    imageData(root, options.publicDir ?? 'public', options.basePath),
    importMetaGlob(root, tsConfigPaths),
    rawResource(root, options.publicDir),
    resources.plugin,
    postcssPlugin(root, 'production'),
    webAliases(entry.renderer, (specifier) =>
      specifier === 'one'
        ? !aliases?.web?.one && !aliases?.client?.one
        : !customizedImport(specifier),
    ),
    platformFiles,
    ...environment.plugins,
  ]
  // bun can generate jsx imports on the relink of cached tsx.
  const fileResolutions: FileResolutions | undefined =
    userPlugins.length || options.plugins?.some((plugin) => plugin.resolve)
      ? undefined
      : { requests: new Set(oneJsxRuntimeSpecifiers), filter: /.*/ }
  const host = createBunPlugin(
    plugins,
    {
      name: 'client',
      consumer: 'client',
      mode: 'production',
      platform: 'web',
    },
    (id, load) => {
      const cached = compiledModules.get(id)
      if (cached && !collectingStyleNames) {
        const { contents } = cached
        if (typeof contents !== 'string') return cached
        const edits = new SourceEdits(contents)
        if (linkedWorkers) background.link(contents, edits)
        if (styleNames.size) {
          for (const match of contents.matchAll(/__one_compiled_style_(_[a-z0-9]{8})/g)) {
            edits.overwrite(
              match.index,
              match.index + match[0].length,
              styleNames.get(match[1]) ?? match[1],
            )
          }
        }
        return edits.hasChanged() ? applySourceEdits(cached, id, edits) : cached
      }
      return mapMaybePromise(load(), (module) => {
        compiledModules.set(id, module)
        return module
      })
    },
    fileResolutions,
  )
  const define = {
    __DEV__: 'false',
    ...environment.define,
    'process.env.ONE_VERIFY_COMPONENTS': options.keepComponentNames
      ? '"true"'
      : '"false"',
  }
  const buildOptions: BuildConfig & { modulePreload: boolean; minChunkSize: number } = {
    conditions: options.oneOptions.bun?.conditions,
    // explicit page entries keep their changing URLs out of the shared runtime.
    entrypoints: [
      `virtual:${entry.id}`,
      ...(entry.pageEntries ?? []).map((file) => resolve(root, routerRoot, file)),
    ],
    naming: {
      entry: options.headlessRuntime
        ? 'client.[ext]'
        : `${hashedAssetDirectory}/client-[hash].[ext]`,
      // flat hashed chunks avoid Bun turning out-of-root symlinks into `_.._`,
      // which Cloudflare Pages refuses to serve and leaks builder paths. a name
      // would come from a module path (`virtual:c`, `[slug]`), whose url the
      // asset host answers with a redirect to its percent-encoded form.
      chunk: `${hashedAssetDirectory}/[hash].[ext]`,
      asset: `${hashedAssetDirectory}/[name]-[hash].[ext]`,
    },
    target: 'browser',
    format: 'esm',
    sourcemap: options.sourcemap ? 'external' : 'none',
    metafile: true,
    splitting: true,
    modulePreload: true,
    minChunkSize: 16384,
    minify: options.keepComponentNames
      ? { identifiers: false, whitespace: true, syntax: true }
      : true,
    publicPath: options.headlessRuntime ? undefined : (options.basePath ?? '') + '/',
    define,
    env: 'disable',
    plugins: [host.plugin],
  }
  let result = await build(buildOptions)
  collectingStyleNames = false
  if (result.success) {
    const names = environment.oneStyles.classNames()
    if (names.length) {
      const reserved = new Set<string>()
      for (const output of result.outputs) {
        if (!/\.(?:js|css)$/.test(output.path)) continue
        const source = await output.text()
        for (const match of source.matchAll(/(?<![\w-])_s[0-9a-z]+(?![\w-])/g)) {
          reserved.add(match[0])
        }
      }
      let index = 0
      for (const name of names) {
        let compact: string
        // names ending in r are reserved for style rules reinserted at runtime.
        do compact = '_s' + (index++).toString(36)
        while (reserved.has(compact) || compact.endsWith('r'))
        styleNames.set(name, compact)
      }
    }
    linkedWorkers = await background.emit(resources.assets, {
      plugins,
      define,
      sourcemap: options.sourcemap,
      conditions: options.oneOptions.bun?.conditions,
    })
    // bun 1.4 loses package sideEffects metadata for imports that match a resolver,
    // even when it declines. relink the cached modules with just the real overrides.
    if (fileResolutions) {
      const requests = [...fileResolutions.requests].map(RegExp.escape).join('|')
      fileResolutions.filter = new RegExp(`^(?:${requests})$`)
    }
    if (fileResolutions || names.length || linkedWorkers)
      result = await build(buildOptions)
  }
  if (result.success) await background.assertLinked(result.outputs)
  compiledModules.clear()
  const styleSource = environment.oneStyles.stylesheet()
  let extractedStyles: { path: string; code: string } | undefined
  if (styleSource) {
    const styles = await build({
      entrypoints: ['one-extracted-styles:entry'],
      target: 'browser',
      external: ['*'],
      minify: true,
      plugins: [
        {
          name: 'one:extracted-styles',
          setup(builder) {
            builder.onResolve({ filter: /^one-extracted-styles:entry$/ }, () => ({
              path: 'style.css',
              namespace: 'one-extracted-styles',
            }))
            builder.onLoad({ filter: /./, namespace: 'one-extracted-styles' }, () => ({
              contents: styleSource,
              loader: 'css',
            }))
          },
        },
      ],
    })
    const css = styles.outputs.find((output) => output.type.startsWith('text/css'))
    if (!css) throw new Error('One build omitted the extracted stylesheet')
    const code = webSchemeColors(await css.text())
    const hash = assetHash(code, 12)
    const path = `/${hashedAssetDirectory}/one-style-${hash}.css`
    resources.assets.set(path, new Blob([code], { type: 'text/css' }))
    extractedStyles = { path, code }
  }
  if (!result.metafile) throw new Error('client build omitted metadata')
  const { assets, outputPaths } = await writeClientAssets({
    appDir: resolve(root, routerRoot),
    clientId: entry.id,
    outdir,
    artifacts: result.outputs,
    mapOutput: host.mapOutput,
    metafile: result.metafile,
    manifest: entry.manifest(),
    pageEntries: entry.pageEntries,
    urlAssets: resources.assets,
    inlineLayoutCSS: options.oneOptions.web?.inlineLayoutCSS,
    extractedStyles,
    basePath: options.basePath,
    headless: Boolean(options.headlessRuntime),
    setupModule: entry.setupModule,
  })
  const urlAssets = result.success
    ? await emitUrlAssets(outdir, resources.assets, outputPaths)
    : []
  if (styleNames.size) assets.styleNames = styleNames
  return { result, outputPaths, urlAssets, assets }
}

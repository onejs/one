import { realpathSync } from 'node:fs'
import { scanStylesheet, webSchemeColors } from './cssSyntax'
import { frameworkModule } from './frameworkFiles'
import { assetHash, hashedAssetDirectory } from './hashedAssets'
import { leavesFolder, modulePath, relative, resolve } from './hostPaths'
import { virtualNamespace } from './types'
import { clientRoutesGlobal } from './webEntry'
import { routeBuildKey, type WebBootstrapPreloads } from './webServerContract'
import type { WebClientAssets } from './types'
import type { RouteManifest } from '@one/route-manifest'
import type { BuildArtifact, BuildMetafile } from 'bun'

const largeChunkBytes = 100_000

export async function writeClientAssets({
  appDir,
  clientId,
  outdir,
  artifacts,
  mapOutput,
  metafile: { inputs, outputs },
  manifest,
  pageEntries,
  urlAssets,
  inlineLayoutCSS,
  extractedStyles,
  basePath = '',
  headless = false,
  setupModule,
}: {
  appDir: string
  clientId: string
  outdir: string
  artifacts: BuildArtifact[]
  mapOutput: (value: unknown) => unknown
  metafile: BuildMetafile
  manifest: RouteManifest
  pageEntries?: readonly string[]
  urlAssets: Map<string, Blob>
  inlineLayoutCSS?: boolean
  extractedStyles?: { path: string; code: string }
  basePath?: string
  headless?: boolean
  setupModule?: string
}) {
  const client = artifacts.find(
    (item) =>
      item.path.endsWith('.js') &&
      outputs[item.path]?.entryPoint === `${virtualNamespace}:${clientId}`,
  )
  if (!client) throw new Error('One build omitted the web client entry')
  const entry = client.path
  const rewritten = new Map<string, string>()
  const cssBundles = new Set(Object.values(outputs).map(({ cssBundle }) => cssBundle))
  const stylesheets = new Map(
    await Promise.all(
      artifacts
        .filter(({ path }) => cssBundles.has(path))
        .map(async (artifact) => {
          const source = await artifact.text()
          const code = webSchemeColors(source)
          const path = artifact.path
          if (code !== source) {
            const href = `/${hashedAssetDirectory}/style-${assetHash(code, 20)}.css`
            rewritten.set(path, href)
            urlAssets.set(href, new Blob([code], { type: artifact.type }))
          }
          const inputs = Object.keys(outputs[path].inputs)
          const critical =
            inlineLayoutCSS === true ||
            inputs.some((input) => input.endsWith('.inline.css'))
          return [path, { code, inputs, critical }] as const
        }),
    ),
  )
  const allCss = outputs[entry]?.cssBundle
  const routeEntries: Record<string, string> = {}
  const routeCss: Record<string, string[]> = {}
  const covered = new Set<string>()
  const url = (path: string) => basePath + (rewritten.get(path) ?? `/${path.slice(2)}`)
  const eager = new Set<string>()
  function visit(input: string) {
    if (eager.has(input)) return
    eager.add(input)
    for (const item of inputs[input]?.imports ?? []) {
      if (!item.external) visit(item.path)
    }
  }
  const entryInput = outputs[entry].entryPoint
  if (entryInput) visit(entryInput)

  const staticDependencies = new Map<string, string[]>()
  function preloadDependencies(path: string) {
    const cached = staticDependencies.get(path)
    if (cached) return cached
    const visited = new Set([path])
    const preloads: string[] = []
    function collect(chunk: string) {
      for (const dependency of outputs[chunk]?.imports ?? []) {
        if (dependency.kind !== 'import-statement') continue
        const child = dependency.path
        if (!outputs[child] || !child.endsWith('.js') || visited.has(child)) continue
        visited.add(child)
        preloads.push(child)
        collect(child)
      }
    }
    collect(path)
    staticDependencies.set(path, preloads)
    return preloads
  }

  const outputByInput = new Map(
    Object.entries(outputs).flatMap<[string, string]>(([path, { entryPoint }]) =>
      entryPoint && path.endsWith('.js') ? [[entryPoint, path]] : [],
    ),
  )
  let bootstrapPreloads: WebBootstrapPreloads | undefined
  if (!headless) {
    const preloadImport = (importer: string | undefined, specifier: string) => {
      const dependency =
        importer &&
        inputs[importer]?.imports.find(
          (item) =>
            item.kind === 'dynamic-import' && (item.original ?? item.path) === specifier,
        )
      if (
        !dependency ||
        !('entryPoint' in dependency) ||
        typeof dependency.entryPoint !== 'string'
      )
        return []
      const path = outputByInput.get(dependency.entryPoint)
      return path ? [path, ...preloadDependencies(path)] : []
    }
    const webApp = relative(
      process.cwd(),
      frameworkModule('packages/one-v3/src/router/webMount'),
    )
    const setup = setupModule ? preloadImport(entryInput, setupModule) : []
    if (eager.has(webApp)) {
      const oneDOMSource = frameworkModule('packages/one-v3/src/react-runtime/browser')
      const oneDOMPath = outputByInput.get(relative(process.cwd(), oneDOMSource))
      const reactDOM = preloadImport(webApp, 'react-dom/client')
      bootstrapPreloads = oneDOMPath
        ? {
            common: setup,
            document: reactDOM,
            spa: [oneDOMPath, ...preloadDependencies(oneDOMPath)],
          }
        : { common: [...setup, ...reactDOM] }
    } else if (setup.length) {
      bootstrapPreloads = { common: setup }
    }
  }

  if (pageEntries) {
    for (const file of pageEntries) {
      const source = resolve(appDir, file)
      // bun records a symlinked page under its real path, even outside the routes folder
      const path =
        outputByInput.get(relative(process.cwd(), source)) ??
        outputByInput.get(relative(process.cwd(), modulePath(realpathSync(source))))
      if (!path) throw new Error(`One build omitted the page module ${file}`)
      routeEntries[file] = path
    }
  } else {
    for (const [input, path] of outputByInput) {
      const route = relative(appDir, resolve(input))
      if (!leavesFolder(route)) routeEntries['./' + route] = path
    }
  }
  for (const [key, path] of Object.entries(routeEntries)) {
    const styles = new Set<string>()
    const visited = new Set([entry])
    function collect(chunk: string) {
      if (visited.has(chunk)) return
      visited.add(chunk)
      const info = outputs[chunk]
      if (!info) return
      for (const item of info.imports) collect(item.path)
      if (info.cssBundle) styles.add(info.cssBundle)
    }
    collect(path)
    if (!styles.size) continue
    routeCss[key] = [...styles]
    for (const style of styles) {
      for (const input of Object.keys(outputs[style].inputs)) covered.add(input)
    }
  }

  const globalCss =
    allCss &&
    Object.keys(outputs[allCss].inputs).some(
      (input) => eager.has(input) || !covered.has(input),
    )
  const stylesByRoute = globalCss
    ? {}
    : Object.fromEntries(
        Object.entries(routeCss).map(([file, paths]) => [file, paths.map(url)]),
      )
  const routeDocumentCss: Record<string, string> = {}
  const combinedMembers: Record<string, string[]> = {}
  const css = globalCss ? [url(allCss)] : []
  const extractedHref = extractedStyles && basePath + extractedStyles.path
  if (extractedHref) css.push(extractedHref)
  const inline: Record<string, string> = {}
  const entryDependencies = preloadDependencies(entry)
  const large = (path: string) => outputs[path].bytes >= largeChunkBytes
  const largeEntryDependencies = entryDependencies.filter(large)
  // every route joining a sheet reuses its rules, so each sheet parses once
  const parsedSheets = new Map<
    string,
    { joinable: boolean; rules: { text: string; declarations: boolean }[] }
  >()
  function sheetRules(code: string) {
    const known = parsedSheets.get(code)
    if (known) return known
    const [, spans, joinable] = scanStylesheet(code)
    const bytes = Buffer.from(code)
    const rules =
      joinable || code === extractedStyles?.code
        ? spans.map(([start, end, declarations]) => ({
            text: bytes
              .toString('utf8', start, end)
              .replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g, ''),
            declarations,
          }))
        : []
    const result = { joinable, rules }
    parsedSheets.set(code, result)
    return result
  }
  function routeSheet(path: string) {
    const sheet = stylesheets.get(path)
    if (!sheet) throw new Error(`One build omitted stylesheet: ${path}`)
    return sheet
  }
  // a sheet under 4 KiB costs less inside the document than as its own request
  // (Astro's default limit)
  const inlined = (code: string, critical: boolean) =>
    critical || Buffer.byteLength(code) < 4096
  const includedStyles = globalCss ? [allCss] : new Set(Object.values(routeCss).flat())
  for (const path of includedStyles) {
    const sheet = routeSheet(path)
    if (inlined(sheet.code, sheet.critical)) inline[url(path)] = sheet.code
  }
  if (extractedHref && inlined(extractedStyles.code, inlineLayoutCSS === true))
    inline[extractedHref] = extractedStyles.code
  if (!globalCss) {
    const combined = new Map<string, string | null>()
    for (const route of manifest.pages) {
      const modules = [
        ...(manifest.document ? [manifest.document] : []),
        ...route.layouts.map(({ file }) => file),
        route.file,
      ]
      const paths = [...new Set(modules.flatMap((file) => routeCss[file] ?? []))]
      if (paths.length < 2 && (!extractedStyles || paths.length === 0)) continue
      const key = paths.join('\0')
      let joined = combined.get(key)
      if (joined === undefined) {
        joined = null
        const sheets = paths.map(routeSheet)
        if (extractedStyles) {
          sheets.unshift({
            code: extractedStyles.code,
            inputs: [],
            critical: inlineLayoutCSS === true,
          })
        }
        const inputs = sheets.flatMap((sheet) => sheet.inputs)
        const critical = sheets[0].critical
        if (
          (extractedStyles || new Set(inputs).size < inputs.length) &&
          sheets.every(
            (sheet, index) =>
              sheet.critical === critical &&
              ((index === 0 && extractedStyles) || sheetRules(sheet.code).joinable),
          )
        ) {
          const source = sheets.map(({ code }) => code).join('\n')
          const seen = new Set<string>()
          const kept: string[] = []
          const rules = sheets.flatMap(({ code }) => sheetRules(code).rules)
          for (let index = rules.length - 1; index >= 0; index--) {
            const { text, declarations } = rules[index]
            if (declarations && seen.has(text)) continue
            if (declarations) seen.add(text)
            kept.push(text)
          }
          const code = kept.reverse().join('')
          if (Buffer.byteLength(code) < Buffer.byteLength(source)) {
            const hash = assetHash(code, 12)
            const path = `/${hashedAssetDirectory}/one-route-${hash}.css`
            urlAssets.set(path, new Blob([code], { type: 'text/css' }))
            joined = basePath + path
            combinedMembers[joined] = [
              ...(extractedHref ? [extractedHref] : []),
              ...paths.map(url),
            ]
            if (inlined(code, critical)) inline[joined] = code
          }
        }
        combined.set(key, joined)
      }
      if (joined) routeDocumentCss[routeBuildKey(route)] = joined
    }
  }
  const bundleEntry = url(entry)
  let entryUrl = bundleEntry
  if (pageEntries || (!headless && Object.keys(stylesByRoute).length)) {
    // the loader is the only module that needs all the page URLs
    const modules = pageEntries?.map(
      (file) =>
        `${JSON.stringify(file)}:()=>import(${JSON.stringify(url(routeEntries[file]))})`,
    )
    const code = `${clientRoutesGlobal}={modules:{${modules?.join(',') ?? ''}},files:${JSON.stringify(stylesByRoute)},includes:${JSON.stringify(combinedMembers)}};await import(${JSON.stringify(bundleEntry)});`
    const path = `/${hashedAssetDirectory}/client-${assetHash(code, 20)}.js`
    urlAssets.set(path, new Blob([code], { type: client.type }))
    entryUrl = basePath + path
  }
  const routePreloads: Record<string, string[]> = {}
  for (const route of manifest.pages) {
    const spa =
      route.mode === 'spa' &&
      !route.layouts.some(({ mode }) => mode === 'ssr' || mode === 'ssg')
    const dependencies = new Set([
      entry,
      ...(spa ? largeEntryDependencies : entryDependencies),
    ])
    const files = [
      ...(manifest.document ? [manifest.document] : []),
      ...route.layouts.map(({ file }) => file),
      route.file,
    ]
    for (const file of files) {
      const path = routeEntries[file]
      if (!path) continue
      const imports = preloadDependencies(path)
      for (const dependency of spa ? imports.filter(large) : imports)
        dependencies.add(dependency)
      dependencies.add(path)
    }
    const preloads = [...dependencies].map(url)
    if (entryUrl !== bundleEntry) preloads.unshift(entryUrl)
    routePreloads[routeBuildKey(route)] = preloads
  }
  const emitted = artifacts.filter(
    ({ path, kind }) =>
      !rewritten.has(path) && (kind !== 'sourcemap' || path.endsWith('.js.map')),
  )
  const emittedPaths = new Set(emitted.map(({ path }) => path))
  for (const { path } of emitted) {
    if (!path.endsWith('.js')) continue
    for (const { path: dependency } of outputs[path]?.imports ?? []) {
      if (
        dependency.endsWith('.js') &&
        outputs[dependency] &&
        !emittedPaths.has(dependency)
      ) {
        throw new Error(`One client chunk ${path} imports missing bundle ${dependency}`)
      }
    }
  }
  const outputPaths = await Promise.all(
    emitted.map(async (artifact) => {
      const path = resolve(outdir, artifact.path)
      if (artifact.kind === 'sourcemap')
        await Bun.write(path, JSON.stringify(mapOutput(await artifact.json())))
      else await Bun.write(path, artifact)
      return path
    }),
  )
  const assets: WebClientAssets = {
    entry: entryUrl,
    bootstrapPreloads: bootstrapPreloads && {
      common: bootstrapPreloads.common.map(url),
      document: bootstrapPreloads.document?.map(url),
      spa: bootstrapPreloads.spa?.map(url),
    },
    entryPreloads: [
      ...(entryUrl === bundleEntry ? [] : [bundleEntry]),
      ...largeEntryDependencies.map(url),
    ],
    staticPreloads: new Map(
      [...staticDependencies].map(([path, dependencies]) => [
        url(path),
        dependencies.map(url),
      ]),
    ),
    routePreloads,
    routeCss: stylesByRoute,
    routeDocumentCss,
    css,
    cssContentsByPath: Object.keys(inline).length ? inline : undefined,
  }
  return { assets, outputPaths: new Set(outputPaths) }
}

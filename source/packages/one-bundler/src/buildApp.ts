import { existsSync, lstatSync, realpathSync } from 'node:fs'
import {
  copyFile,
  cp,
  mkdir,
  mkdtemp,
  readdir,
  unlink,
  writeFile,
} from 'node:fs/promises'
import { buildClient } from './buildClient'
import { buildServer } from './buildServer'
import { writeNodeListener, writeVercelOutput } from './deployment'
import { removeRetrying, renameRetrying } from './hostFiles'
import { leavesFolder } from './hostPaths'
import { dirname, join, modulePath, relative, resolve } from './hostPaths'
import {
  loadOneOptions,
  webRendering,
  loadProjectRoutes,
  type OneProjectOptions,
  type WebAppFlags,
} from './projectOptions'
import { scanBundleForSecrets } from './securityScan'
import { emitUrlAssets } from './urlResource'
import { createWebBackground } from './webBackground'
import type { CompilerPlugin } from './types'

type BuildAppOptions = {
  root: string
  routerRoot?: string
  outdir: string
  target: 'node' | 'bun' | 'workerd' | 'static'
  basePath?: string
  oneOptions?: OneProjectOptions
  cacheKey: string
  keepComponentNames?: boolean
  flags?: WebAppFlags
  clientEnvironment?: Record<string, string>
  serverEnvironment?: Record<string, string>
  publicDir?: string
  clientPlugins?: readonly CompilerPlugin[]
  serverPlugins?: readonly CompilerPlugin[]
  renderer?: string
}

function checkAssetsDirectory(publicRoot: string, assets: string) {
  const publicToAssets = relative(publicRoot, assets)
  if (publicToAssets === '' || !leavesFolder(publicToAssets)) {
    throw new Error('build assets directory must be outside the public directory')
  }
}

export async function buildApp(options: BuildAppOptions) {
  // bun names modules by their real path, so plugins that place a module relative to
  // the project need the project's real path too
  const root = modulePath(realpathSync(resolve(options.root)))
  const oneOptions = options.oneOptions ?? (await loadOneOptions(root))
  const rendering = webRendering(oneOptions, options)
  const deploy = oneOptions.web?.deploy
  const platform = typeof deploy === 'string' ? deploy : deploy?.target
  const staticExport = options.target === 'static'
  const target = staticExport
    ? 'static'
    : platform === 'cloudflare'
      ? 'workerd'
      : platform
        ? 'node'
        : options.target
  const basePath = (options.basePath ?? '').replace(/\/$/, '')
  if (
    basePath &&
    (!staticExport ||
      !/^(?:\/[\w.~%-]+)+$/.test(basePath) ||
      new URL(basePath, 'https://one.local').pathname !== basePath)
  ) {
    throw new Error('the static base path must be a URL path such as /app')
  }
  const assets = staticExport
    ? resolve(options.outdir)
    : resolve(options.outdir, 'assets')
  const server = resolve(options.outdir, 'server')
  const publicRoot = resolve(root, options.publicDir ?? 'public')
  checkAssetsDirectory(publicRoot, assets)
  // files left from an earlier build would deploy with this one; a static export
  // already builds into a fresh staging folder
  if (!staticExport) {
    const out = resolve(options.outdir)
    const toRoot = relative(existsSync(out) ? realpathSync(out) : out, root)
    if (toRoot === '' || !leavesFolder(toRoot))
      throw new Error('the build output folder must not contain the project')
    await Promise.all(
      [assets, server].map((path) =>
        removeRetrying(path, { recursive: true, force: true }),
      ),
    )
  }
  const common = {
    root,
    projectRoutes: await loadProjectRoutes(root, oneOptions, options.routerRoot),
    oneOptions,
    cacheKey: options.cacheKey,
    flags: options.flags,
    publicDir: options.publicDir,
    renderer: rendering.renderer,
    basePath,
  }
  const background = createWebBackground({ root, development: false, basePath })
  const client = await buildClient(
    {
      ...common,
      outdir: assets,
      keepComponentNames: options.keepComponentNames,
      environment: options.clientEnvironment,
      plugins: rendering.clientPlugins,
    },
    background,
  )
  if (!client.result.success)
    throw new AggregateError(client.result.logs, 'client build failed')
  const { outputPaths } = client
  const builtServer = await buildServer(
    {
      ...common,
      outdir: server,
      target,
      environment: options.serverEnvironment,
      plugins: rendering.serverPlugins,
      client: client.assets,
      staticAssets: {
        directory: assets,
        reserved: new Set([...outputPaths, ...client.urlAssets]),
      },
    },
    background,
  )
  if (builtServer.result && !builtServer.result.success)
    throw new AggregateError(builtServer.result.logs, 'server build failed')
  const generatedPaths = new Set([...outputPaths, ...builtServer.staticPaths])
  const serverUrlAssets = await emitUrlAssets(
    assets,
    builtServer.urlAssets,
    generatedPaths,
  )
  const versionPath = join(assets, 'version.json')
  if (
    [...generatedPaths, ...client.urlAssets, ...serverUrlAssets].includes(versionPath)
  ) {
    throw new Error('version.json collides with generated output')
  }
  const generatedSet = new Set([
    ...generatedPaths,
    ...client.urlAssets,
    ...serverUrlAssets,
    versionPath,
  ])
  const generatedAncestors = new Set<string>()
  for (const path of generatedSet) {
    for (
      let parent = dirname(path);
      parent !== assets && parent !== dirname(parent);
      parent = dirname(parent)
    ) {
      if (generatedAncestors.has(parent)) break
      generatedAncestors.add(parent)
    }
  }
  const fileCopies: { from: string; to: string; symlink: boolean }[] = []
  async function collectPublic(source: string, destination: string) {
    const entries = await readdir(source, { withFileTypes: true }).catch(
      (error: NodeJS.ErrnoException) => {
        if (source === publicRoot && error.code === 'ENOENT') return []
        throw error
      },
    )
    await mkdir(destination, { recursive: true })
    const subdirs: Promise<void>[] = []
    for (const entry of entries) {
      const from = join(source, entry.name)
      const to = join(destination, entry.name)
      if (generatedSet.has(to) || (!entry.isDirectory() && generatedAncestors.has(to))) {
        throw new Error(`public asset collides with generated output: ${from}`)
      }
      if (entry.isDirectory()) {
        subdirs.push(collectPublic(from, to))
      } else {
        fileCopies.push({ from, to, symlink: entry.isSymbolicLink() })
      }
    }
    await Promise.all(subdirs)
  }
  await collectPublic(publicRoot, assets)
  let nextCopy = 0
  await Promise.all(
    Array.from({ length: Math.min(32, fileCopies.length) }, async () => {
      while (nextCopy < fileCopies.length) {
        const { from, to, symlink } = fileCopies[nextCopy++]!
        if (symlink) {
          if (lstatSync(to, { throwIfNoEntry: false })?.isSymbolicLink()) await unlink(to)
          await cp(from, to, { dereference: true, recursive: true })
        } else {
          await copyFile(from, to)
        }
      }
    }),
  )
  await writeFile(versionPath, JSON.stringify({ version: options.cacheKey }))
  const scan = oneOptions.build?.securityScan
  if (scan !== false) {
    const level =
      typeof scan === 'string' ? scan : (typeof scan === 'object' && scan.level) || 'warn'
    const safePatterns = typeof scan === 'object' ? scan.safePatterns : undefined
    const findings = await scanBundleForSecrets(assets, safePatterns)
    if (findings.length) {
      const locations = findings.map(
        ({ file, line, label }) => `  ${file}:${line} ${label}`,
      )
      const message = ['Possible secrets in client bundles:', ...locations].join('\n')
      if (level === 'error') throw new Error(message)
      console.warn(message)
    }
  }
  if (target === 'bun' || target === 'node')
    await writeNodeListener(server, Boolean(oneOptions.skipEnv))
  if (!staticExport && platform === 'vercel') {
    await writeVercelOutput({
      root,
      assets,
      server,
      staticPaths: builtServer.staticPaths,
      loaderPaths: builtServer.loaderPaths,
    })
  }
  return {
    assets,
    server: staticExport ? undefined : join(server, 'server.mjs'),
    client,
    builtServer,
  }
}

export async function exportStaticApp(options: Omit<BuildAppOptions, 'target'>) {
  const destination = resolve(options.outdir)
  checkAssetsDirectory(resolve(options.root, options.publicDir ?? 'public'), destination)
  const parent = dirname(destination)
  await mkdir(parent, { recursive: true })
  const work = await mkdtemp(join(parent, '.one-export-'))
  const staged = join(work, 'new')
  const previous = join(work, 'previous')
  const merged = destination !== resolve(options.root, 'dist/static')
  const undo: (() => Promise<void>)[] = []

  async function publish(source: string, to: string, backup: string) {
    const existing = lstatSync(to, { throwIfNoEntry: false })
    if (merged && existing?.isDirectory() && lstatSync(source).isDirectory()) {
      const entries = await readdir(source)
      // publish the version marker after its assets
      for (const name of entries.sort(
        (a, b) => Number(a === 'version.json') - Number(b === 'version.json'),
      )) {
        await publish(join(source, name), join(to, name), join(backup, name))
      }
      return
    }
    if (merged && existing && existing.isDirectory() !== lstatSync(source).isDirectory())
      throw new Error(`export output conflicts with existing path: ${to}`)
    if (existing) {
      await mkdir(dirname(backup), { recursive: true })
      await renameRetrying(to, backup)
      undo.push(() => renameRetrying(backup, to))
    }
    await renameRetrying(source, to)
    undo.push(() => renameRetrying(to, source))
  }

  let recovered = true
  try {
    await buildApp({ ...options, outdir: staged, target: 'static' })
    await publish(staged, destination, previous)
  } catch (error) {
    try {
      for (const restore of undo.reverse()) await restore()
    } catch (rollbackError) {
      recovered = false
      throw new AggregateError(
        [error, rollbackError],
        `export recovery files are in ${work}`,
      )
    }
    throw error
  } finally {
    if (recovered) await removeRetrying(work, { recursive: true, force: true })
  }
  return destination
}

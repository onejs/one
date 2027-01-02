import { execFile } from 'node:child_process'
import { createHash, randomUUID } from 'node:crypto'
import { existsSync, readFileSync, statSync, watch, type FSWatcher } from 'node:fs'
import { mkdir, readFile, realpath, rename, writeFile } from 'node:fs/promises'
import { builtinModules, createRequire } from 'node:module'
import { pathToFileURL } from 'node:url'
import { promisify } from 'node:util'
import {
  virtualNamespace,
  type BuildEnvironment,
  type CompilerPlugin,
  type ImportKind,
  type LoadedModule,
} from '@one/bundler'
import { createBunPlugin } from '@one/bundler/bun'
import { bunExecutable, bunEnvironment, isBunEmbedded } from '@one/bundler/bun-process'
import { frameworkFile, frameworkModule } from '@one/bundler/framework-files'
import {
  removeRetrying,
  watchFolder,
  watchRevision,
  watchStat,
} from '@one/bundler/host-files'
import {
  basename,
  dirname,
  isAbsolute,
  join,
  moduleId,
  modulePath,
  resolve,
} from '@one/bundler/host-paths'
import {
  createModuleResolver,
  type ModuleResolveOptions,
} from '@one/bundler/module-resolver'
import {
  hideTopLevelAwaits,
  restoreTopLevelAwaits,
  scanModuleInput,
  scanModuleOutput,
  scanSource,
  scannedModuleInputs,
} from '@one/bundler/module-syntax'
import { parseSync } from '@one/bundler/oxc'
import { runOxcInBackground } from '@one/bundler/oxc-worker'
import {
  backgroundWorkerSource,
  createCompilerPipeline,
  extractNativeBackground,
  type NativeBackgroundEntry,
} from '@one/bundler/pipeline'
import { SourceEdits } from '@one/bundler/source-edits'
import {
  createPathsMatcher,
  getTsconfig,
  resolveTsconfigExtends,
} from '@one/bundler/tsconfig-paths'
import { userBunPlugins } from '@one/bundler/user-bun-plugins'
import { createServerCss } from '@one/bundler/web-css'
import { platformSuffixes } from '@one/route-manifest'
import {
  composeSourceMaps,
  parseFlatSourceMap,
  remapSourceMap,
  SourceMapTrace,
  type FlatSourceMap,
} from '../../one-bundler/src/sourceMap'
import { nativeTypeScriptSource } from './aot'
import { applyRegisteredAotSources } from './aot-typed-packages'
import { hasNativeAssetPlugin, nativeAssetUrls, servedNativeAssetPlugin } from './assets'
import { commandLineBatches } from './commandLine'
import { jsonArray, jsonObject, jsonRecord, jsonString } from './json'
import type {
  NativeBundle,
  NativePlatform,
  NativeReleaseBundle,
  NativeAotModule,
  NativeUpdate,
  Revision,
} from './types'
import type { BunPlugin } from '@one/bundler/user-bun-plugins'

const execute = promisify(execFile)
const serverOnlyFile = /\.server(?:\.[cm]?[jt]sx?)?$/
const emptyModule = 'one:empty-module'
const unavailableNodeModule = 'one:node-module:'
const nodeBuiltins = new Set(builtinModules)

function skipTrivia(source: string, pos: number, limit: number) {
  while (pos < limit) {
    const ch = source.charCodeAt(pos)
    if (ch === 32 || ch === 9 || ch === 10 || ch === 13 || ch === 12 || ch === 11) {
      pos++
      continue
    }
    if (ch === 47 && pos + 1 < limit) {
      const next = source.charCodeAt(pos + 1)
      if (next === 47) {
        const nl = source.indexOf('\n', pos + 2)
        pos = nl === -1 || nl >= limit ? limit : nl + 1
        continue
      }
      if (next === 42) {
        const end = source.indexOf('*/', pos + 2)
        pos = end === -1 || end + 2 > limit ? limit : end + 2
        continue
      }
    }
    break
  }
  return pos
}

// Bun and native AoT compile TypeScript with useDefineForClassFields: true, so
// uninitialized `override` / `!` declarations (common in packages authored for
// useDefineForClassFields: false, such as TanStack Query) emit own fields set to
// undefined and shadow inherited prototype methods. Mark them ambient `declare`
// so TypeScript keeps their types while JS emits no shadowing field.
function preserveAmbientClassFields(id: string, module: LoadedModule): LoadedModule {
  if (
    (module.loader !== 'ts' && module.loader !== 'tsx') ||
    typeof module.contents !== 'string'
  )
    return module
  const source = module.contents
  if (
    !/\bclass\b/.test(source) ||
    (!source.includes('override') && !source.includes('!'))
  )
    return module
  const parsed = parseSync(id, source, { lang: module.loader })
  if (parsed.errors.length) return module

  let edits: SourceEdits | undefined
  const stack: unknown[] = [parsed.program]
  while (stack.length) {
    const node = stack.pop()
    if (!node || typeof node !== 'object') continue
    if (Array.isArray(node)) {
      for (const item of node) stack.push(item)
      continue
    }
    if (!jsonObject(node)) continue
    if (node.declare) continue
    if (
      (node.type === 'ClassDeclaration' || node.type === 'ClassExpression') &&
      node.superClass &&
      jsonObject(node.body) &&
      Array.isArray(node.body.body)
    ) {
      for (const member of node.body.body) {
        if (!jsonObject(member)) continue
        if (
          member.type !== 'PropertyDefinition' ||
          member.value ||
          member.declare ||
          (!member.override && !member.definite)
        )
          continue
        const decorators = member.decorators
        if (Array.isArray(decorators) && decorators.length) continue
        const key = member.key
        if (
          !jsonObject(key) ||
          key.type === 'PrivateIdentifier' ||
          typeof member.start !== 'number' ||
          typeof member.end !== 'number' ||
          typeof key.start !== 'number' ||
          typeof key.end !== 'number'
        )
          continue

        let pos = member.start
        let nameStart = key.start
        let overrideStart = -1
        let overrideEnd = -1
        let readonlyStart = -1
        while (pos < key.start) {
          pos = skipTrivia(source, pos, key.start)
          if (pos >= key.start) break
          if (member.computed && source.charCodeAt(pos) === 91) {
            nameStart = pos
            break
          }
          const wordStart = pos
          while (pos < key.start && /[A-Za-z_]/.test(source[pos]!)) pos++
          if (pos === wordStart) break
          const word = source.slice(wordStart, pos)
          if (word === 'override') {
            overrideStart = wordStart
            overrideEnd = pos
          } else if (word === 'readonly') {
            readonlyStart = wordStart
          }
        }

        edits ??= new SourceEdits(source)
        if (overrideStart !== -1) edits.overwrite(overrideStart, overrideEnd, 'declare')
        else
          edits.prependLeft(readonlyStart !== -1 ? readonlyStart : nameStart, 'declare ')

        if (member.definite) {
          let after = key.end
          if (member.computed) {
            after = skipTrivia(source, after, member.end)
            if (source.charCodeAt(after) === 93) after++
          }
          after = skipTrivia(source, after, member.end)
          if (source.charCodeAt(after) === 33) edits.remove(after, after + 1)
        }
      }
    }
    for (const value of Object.values(node)) {
      if (value && typeof value === 'object') stack.push(value)
    }
  }

  if (!edits) return module
  const map = composeSourceMaps(
    edits
      .generateMap({
        source: pathToFileURL(id).href,
        includeContent: true,
        hires: true,
      })
      .toString(),
    module.map,
  )
  return { ...module, contents: edits.toString(), map }
}

function sameList<T>(a: readonly T[], b: readonly T[]) {
  return a.length === b.length && a.every((value, index) => value === b[index])
}

function lineStarts(source: string) {
  const lines = [0]
  let newline = source.indexOf('\n')
  while (newline !== -1) {
    lines.push(newline + 1)
    newline = source.indexOf('\n', newline + 1)
  }
  return lines
}

type MetadataImport = { path: string; kind: string }
type InputMetadata = { imports: MetadataImport[]; format: 'esm' | 'cjs' | 'json' }
type OutputMetadata = { entryPoint?: string }

function isMetadataImport(value: unknown): value is MetadataImport {
  return jsonObject(value) && jsonString(value.path) && jsonString(value.kind)
}

function isInputMetadata(value: unknown): value is InputMetadata {
  return (
    jsonObject(value) &&
    (value.format === 'esm' || value.format === 'cjs' || value.format === 'json') &&
    jsonArray(value.imports, isMetadataImport)
  )
}

function isOutputMetadata(value: unknown): value is OutputMetadata {
  return (
    jsonObject(value) && (value.entryPoint === undefined || jsonString(value.entryPoint))
  )
}

function parseMetadata(value: unknown) {
  if (
    !jsonObject(value) ||
    !jsonRecord(value.inputs, isInputMetadata) ||
    !jsonRecord(value.outputs, isOutputMetadata)
  )
    throw new Error('Invalid Bun build metadata')
  return { inputs: value.inputs, outputs: value.outputs }
}

interface CompiledModule {
  id: string
  format: 'esm' | 'cjs'
  topLevelAwait: boolean
  code: string
  map: FlatSourceMap
  dependencies: Record<string, string>
  deferred: ReadonlySet<string>
  watchFiles: readonly string[]
  watchDirectories: readonly string[]
  aot: NativeAotModule
  background?: readonly NativeBackgroundEntry[]
}

type ResolvedImport = MetadataImport & { optional: boolean; target: string | null }

function deferredDependencies(imports: readonly ResolvedImport[]) {
  const dynamic = new Set<string>()
  const eager = new Set<string>()
  for (const { target, kind } of imports)
    if (target) (kind === 'dynamic-import' ? dynamic : eager).add(target)
  return dynamic.difference(eager)
}

type CachedModule = Pick<
  CompiledModule,
  'code' | 'map' | 'format' | 'topLevelAwait' | 'dependencies'
> & { key: string; imports: ResolvedImport[] }

function isResolvedImport(value: unknown): value is ResolvedImport {
  return (
    jsonObject(value) &&
    jsonString(value.path) &&
    jsonString(value.kind) &&
    typeof value.optional === 'boolean' &&
    (value.target === null || jsonString(value.target))
  )
}

function cachedModule(value: unknown, key: string): CachedModule | undefined {
  if (
    !jsonObject(value) ||
    value.key !== key ||
    !jsonString(value.code) ||
    (value.format !== 'esm' && value.format !== 'cjs') ||
    typeof value.topLevelAwait !== 'boolean' ||
    !jsonRecord(value.dependencies, jsonString) ||
    !jsonArray(value.imports, isResolvedImport)
  )
    return
  return {
    key,
    code: value.code,
    map: parseFlatSourceMap(value.map),
    format: value.format,
    topLevelAwait: value.topLevelAwait,
    dependencies: value.dependencies,
    imports: value.imports,
  }
}

function compilerConfigs(directories: string[]) {
  const inputs = new Map<string, string>()
  function add(path: string) {
    if (inputs.has(path)) return
    const source = readFileSync(path, 'utf8')
    inputs.set(path, source)
    const config: unknown = Bun.JSONC.parse(source)
    if (!jsonObject(config)) return
    const parents = Array.isArray(config.extends) ? config.extends : [config.extends]
    for (const parent of parents) {
      if (!jsonString(parent)) continue
      const resolved = resolveTsconfigExtends(path, parent)
      if (resolved) add(resolved)
    }
  }
  for (const directory of directories) {
    const config = getTsconfig(directory)
    if (config) add(config.path)
  }
  return [...inputs]
}

export interface NativeEngineOptions {
  root: string
  entry: string
  platform: NativePlatform
  cacheDir: string
  dependencyRoot?: string
  bun?: string
  serverUrl?: string
  hotPath?: string
  deferredRouteUrl?: string
  reactDevtools?: string
  define?: Record<string, string>
  alias?: Record<string, string>
  conditions?: readonly string[]
  projectPackages?: readonly string[]
  plugins?: readonly CompilerPlugin[]
  bunPlugins?: readonly BunPlugin[]
  // served URL for an asset referenced by a module
  assetUrl?: (file: string) => string
  onUpdate?: (update: NativeUpdate) => void
  rebuildNativeHost?: () => Promise<void>
}

export type WebEngineOptions = Omit<NativeEngineOptions, 'platform'> & {
  platform: 'web'
  refreshRouteRoot: string
  watch?: boolean
}

export function createNativeDevEngine(options: NativeEngineOptions) {
  return createNativeEngine(options, true)
}

export function createWebDevEngine(options: WebEngineOptions) {
  return createNativeEngine(options, true)
}

export async function buildNativeBundle(
  options: Omit<NativeEngineOptions, 'serverUrl' | 'onUpdate'>,
) {
  const engine = await createNativeEngine(options, false)
  try {
    return {
      ...(await engine.getBundle()),
      mode: 'production',
      aot: await engine.getAotGraph(),
    } satisfies NativeReleaseBundle
  } finally {
    await engine.close()
  }
}

export async function buildNativeModuleSource(
  options: Omit<NativeEngineOptions, 'serverUrl' | 'onUpdate'>,
  embeddedModule: (id: string) => string | undefined,
) {
  const engine = await createNativeEngine(options, false)
  try {
    return await engine.getModuleSource(embeddedModule)
  } finally {
    await engine.close()
  }
}

async function createNativeEngine(
  options: NativeEngineOptions | WebEngineOptions,
  dev: boolean,
) {
  const root = modulePath(await realpath(resolve(options.root)))
  const projectImporter = join(root, 'package.json')
  const projectPackages = new Set(options.projectPackages)
  const dependencyPaths = options.dependencyRoot
    ? (createRequire(join(options.dependencyRoot, 'package.json')).resolve.paths('one') ??
      [])
    : []
  await mkdir(options.cacheDir, { recursive: true })
  const cache = join(modulePath(await realpath(options.cacheDir)), randomUUID())
  // sources keep their paths across starts: refresh family ids name them, and
  // the module cache keeps only code that names no per-start path
  const sources = join(dirname(cache), 'sources')
  const buildCwd = root
  const epoch = randomUUID()
  const bun = options.bun ?? 'bun'
  const buildInProcess =
    (options.platform === 'web' || options.platform === 'windows') &&
    bun === bunExecutable
      ? (await import('bun')).build
      : undefined
  const metadataCwd = buildInProcess
    ? modulePath(await realpath(process.cwd()))
    : buildCwd
  const { assetUrl } = options
  const plugins: readonly CompilerPlugin[] = [
    ...(await userBunPlugins(
      options.bunPlugins,
      root,
      'browser',
      dev ? 'development' : 'production',
    )),
    ...(assetUrl
      ? [
          servedNativeAssetPlugin(options, (file) => {
            const url = assetUrl(file)
            // root-relative and bundle-relative asset urls follow the bundle's own address
            const value = /^\.?\//.test(url)
              ? `(typeof globalThis.__sootsim_bundle_url === 'string' && /^https?:\\/\\//.test(globalThis.__sootsim_bundle_url) ? new URL(${JSON.stringify(url)}, globalThis.__sootsim_bundle_url).href : ${JSON.stringify(url)})`
              : JSON.stringify(url)
            return {
              contents: `module.exports = ${value}`,
              loader: 'js',
              watchFiles: [file],
            }
          }),
        ]
      : []),
    ...(options.plugins ?? []),
    ...(options.platform !== 'web' && (assetUrl || hasNativeAssetPlugin(options.plugins))
      ? [nativeAssetUrls]
      : []),
    {
      name: emptyModule,
      load: {
        filter: /^one:empty-module$/,
        run: () => ({ contents: 'module.exports = {}', loader: 'js' }),
      },
    },
    {
      name: unavailableNodeModule,
      load: {
        filter: /^one:node-module:/,
        run: (id) => ({
          contents: `throw new Error(${JSON.stringify(`native code cannot load the Node module ${id.slice(unavailableNodeModule.length)}`)})`,
          loader: 'js',
        }),
      },
    },
  ]
  const resolvePlugins = plugins.flatMap((plugin) =>
    plugin.resolve ? [{ name: plugin.name, resolve: plugin.resolve.bind(plugin) }] : [],
  )
  const environment: BuildEnvironment = {
    name: options.platform,
    consumer: 'client',
    mode: dev ? 'development' : 'production',
    platform: options.platform,
  }
  const define = {
    'process.env.NODE_ENV': JSON.stringify(environment.mode),
    __DEV__: String(dev),
    'process.env.ONE_PLATFORM': JSON.stringify(options.platform),
    ...options.define,
    // a native dev bundle reaches loaders and public/ through the dev server unless the app names its own
    ...(dev &&
      options.platform !== 'web' &&
      options.serverUrl &&
      !process.env.ONE_SERVER_URL && {
        'process.env.ONE_SERVER_URL': JSON.stringify(options.serverUrl),
      }),
  }
  // hosted previews use production React and reload the app on edits
  const reactFastRefresh = dev && define['process.env.NODE_ENV'] !== '"production"'
  const compiler = options.platform === 'ios' && Bun.which(bun)
  const compilerStat = compiler ? statSync(compiler) : undefined
  const compilerKey =
    compilerStat &&
    createHash('sha256')
      .update(
        JSON.stringify([
          4,
          dev,
          compiler,
          compilerStat.size,
          compilerStat.mtimeMs,
          define,
          compilerConfigs([buildCwd, dirname(cache)]),
        ]),
      )
      .digest('hex')
  const moduleReceipt = join(dirname(cache), 'ios-modules.json')
  const lastBuild: unknown =
    compilerKey && existsSync(moduleReceipt)
      ? JSON.parse(await readFile(moduleReceipt, 'utf8'))
      : undefined
  const previousModules = jsonObject(lastBuild) ? lastBuild : {}
  const nextModules: Record<string, CachedModule> = Object.create(null)
  // modules compiled rather than reused; with none, the receipt already holds the graph
  let compiledModules = 0
  const pipeline = createCompilerPipeline(plugins, environment)
  const virtualPrefix = `${virtualNamespace}:`
  const hotPath = options.hotPath ?? '/native.hot'
  const socketUrl =
    options.serverUrl && options.platform !== 'web'
      ? new URL(hotPath, options.serverUrl)
      : undefined
  if (socketUrl) socketUrl.protocol = socketUrl.protocol === 'https:' ? 'wss:' : 'ws:'
  const hotUrl =
    options.platform === 'web' && options.serverUrl ? hotPath : socketUrl?.href
  const modules = new Map<string, CompiledModule>()
  const ordinals = new Map<string, number>()
  const maps = new Map<string, string>()
  const watchers = new Map<string, ReturnType<typeof watchFolder>>()
  let rootWatcher: FSWatcher | undefined
  const underRoot = (path: string) => path === root || path.startsWith(root + '/')
  let watchOwners = new Map<string, Set<string>>()
  let directoryOwners = new Map<string, Set<string>>()
  // a directory owner depends on the entries a directory lists (resolution and
  // globs); macOS also reports metadata-only events on watched directories,
  // which must not invalidate it.
  const directoryListings = new Map<string, string>()
  let deferredModules = new Set<string>()
  const dirty = new Set<string>()
  const revisions = new Map<string, string>()
  function markChanged(file: string) {
    if (revisions.has(file)) {
      const next = watchRevision(file)
      if (revisions.get(file) === next) return
      revisions.set(file, next)
    }
    for (const id of watchOwners.get(file) ?? []) dirty.add(id)
  }
  let failedUpdate:
    | { files: Set<string>; directories: Set<string>; error: unknown }
    | undefined
  let scheduled: ReturnType<typeof setTimeout> | undefined
  let watcherSweep: ReturnType<typeof setTimeout> | undefined
  function scheduleWatcherSweep(delay = 500) {
    if (closed || process.platform !== 'darwin' || (!rootWatcher && !watchers.size))
      return
    clearTimeout(watcherSweep)
    watcherSweep = setTimeout(() => {
      watcherSweep = undefined
      if (closed || (!rootWatcher && !watchers.size)) return
      const started = performance.now()
      if (!scheduled && !pendingUpdates) flushWatchedUpdates()
      scheduleWatcherSweep(Math.max(500, Math.ceil((performance.now() - started) * 100)))
    }, delay)
  }
  const web = options.platform === 'web'
  const deferredRoutes = web || options.deferredRouteUrl !== undefined
  const reactNative = !web && !options.conditions?.includes('one-native')
  const resolveOptions = {
    extensions: [
      ...platformSuffixes(options.platform).flatMap((platform) =>
        ['tsx', 'ts', 'jsx', 'js'].map((ext) => `.${platform}.${ext}`),
      ),
      '.tsx',
      '.ts',
      '.jsx',
      '.js',
      '.mjs',
      '.cjs',
      '.json',
    ],
    extensionAlias: web
      ? undefined
      : {
          '.js': ['.js', '.ts', '.tsx'],
          '.mjs': ['.mjs', '.mts'],
          '.cjs': ['.cjs', '.cts'],
        },
    mainFields: reactNative
      ? ['react-native', 'browser', 'main', 'module']
      : ['browser', 'module', 'main'],
    aliasFields: reactNative ? ['react-native', 'browser'] : ['browser'],
    alias: options.alias,
    modules: ['node_modules', join(root, 'node_modules'), ...dependencyPaths],
  } satisfies ModuleResolveOptions
  function createGraphResolver(missingDirectories?: Set<string>) {
    const create = createModuleResolver({ workspaceSource: !web })
    const conditions = [
      ...(options.conditions ?? []),
      ...(web ? ['browser'] : []),
      ...(reactNative ? ['react-native'] : []),
    ]
    const resolvers = {
      import: create({
        ...resolveOptions,
        conditionNames: [...conditions, 'import', 'default'],
      }),
      require: create({
        ...resolveOptions,
        conditionNames: [...conditions, 'require', 'default'],
      }),
      // a guarded require of a package the app never installed stays missing, as in metro:
      // our own copy is not the app's
      optionalRequire: create({
        ...resolveOptions,
        modules: ['node_modules', join(root, 'node_modules')],
        conditionNames: [...conditions, 'require', 'default'],
      }),
    }
    // plugin hooks see the full importer; the filesystem resolver uses its directory.
    const paths = new Map<string, ReturnType<typeof resolvers.import>>()

    function resolveModule(specifier: string, importer: string, kind: string): string
    function resolveModule(
      specifier: string,
      importer: string,
      kind: string,
      optional: boolean,
    ): string | undefined
    function resolveModule(
      specifier: string,
      importer: string,
      kind: string,
      optional = false,
    ): string | undefined {
      specifier = moduleId(specifier)
      if (specifier === 'react-refresh/runtime') return '@one/refresh'
      if (options.platform !== 'web' && serverOnlyFile.test(specifier))
        return virtualPrefix + emptyModule
      const importKind: ImportKind =
        kind === 'require-call'
          ? 'require'
          : kind === 'dynamic-import'
            ? 'dynamic-import'
            : 'import'
      for (const plugin of resolvePlugins) {
        const result = plugin.resolve(specifier, importer, environment, importKind)
        if (!result) continue
        if (result.kind === 'virtual') return `${virtualPrefix}${result.id}`
        if (result.external)
          throw new Error(`native module cannot be external: ${specifier} in ${importer}`)
        if (!isAbsolute(result.path))
          throw new Error(
            `${plugin.name}: resolved file path must be absolute: ${result.path}`,
          )
        if (options.platform !== 'web' && serverOnlyFile.test(result.path))
          return virtualPrefix + emptyModule
        return dev || options.platform === 'web'
          ? result.path
          : nativeTypeScriptSource(result.path, options.platform)
      }
      if (importer.startsWith(virtualPrefix) && isAbsolute(specifier)) return specifier
      if (specifier.startsWith('node:')) {
        // a dynamic import only fails if that branch runs, as it would in an esm host
        if (kind === 'dynamic-import')
          return virtualPrefix + unavailableNodeModule + specifier
        throw new Error(
          `native code cannot import a Node module: ${specifier} in ${importer}`,
        )
      }
      const mode =
        importKind !== 'require' ? 'import' : optional ? 'optionalRequire' : 'require'
      let origin = isAbsolute(importer) ? importer : projectImporter
      if (projectPackages.size && !specifier.startsWith('.') && !isAbsolute(specifier)) {
        const name = specifier.split('/', specifier.startsWith('@') ? 2 : 1).join('/')
        if (projectPackages.has(name)) origin = projectImporter
      }
      const key = web ? `${mode}\0${dirname(origin)}\0${specifier}` : undefined
      let result = key === undefined ? undefined : paths.get(key)
      if (result === undefined) {
        result = resolvers[mode](origin, specifier)
        if (key !== undefined && (result.path || result.ignored)) paths.set(key, result)
      }
      if (!result.path) {
        if (options.platform === 'web' && result.ignored)
          return virtualPrefix + emptyModule
        if (nodeBuiltins.has(specifier))
          throw new Error(
            `native code cannot import a Node module: ${specifier} in ${importer}`,
          )
        if (optional) return
        if (missingDirectories) {
          const tsconfig = getTsconfig(dirname(origin))
          const targets =
            specifier.startsWith('.') || isAbsolute(specifier)
              ? [resolve(dirname(origin), specifier)]
              : ((tsconfig && createPathsMatcher(tsconfig)?.(specifier)) ?? [])
          for (const target of targets) {
            // bun rereads a directory after missing a path in it, but not after missing an alias
            const added = resolvers[mode](origin, target)
            if (added.path) {
              result = added
              break
            }
            let directory = dirname(target)
            while (!watchStat(directory)?.isDirectory()) directory = dirname(directory)
            missingDirectories.add(directory)
          }
        }
        if (!result.path)
          throw new Error(
            `cannot resolve ${specifier} in ${importer}: ${result.error ?? 'path ignored'}`,
          )
      }
      if (options.platform !== 'web' && serverOnlyFile.test(result.path))
        return virtualPrefix + emptyModule
      return dev || options.platform === 'web'
        ? result.path
        : nativeTypeScriptSource(result.path, options.platform)
    }
    return resolveModule
  }

  let sequence = 0
  let batch = 0
  let closed = false
  let work: Promise<unknown> = Promise.resolve()
  let compilingRoutes = false
  let pendingUpdates = 0
  let preparedUpdate: Promise<CompiledModule[] | undefined> | undefined
  // an update takes every file saved until its turn comes
  let waitingUpdate: { changed: Set<string>; ahead: typeof preparedUpdate } | undefined
  const bootstrapResolver = createGraphResolver()
  const entry = bootstrapResolver(options.entry, projectImporter, 'import-statement')
  const runtimePath = frameworkModule('packages/one-native-engine/src/runtime')

  function enqueue<T>(operation: () => Promise<T>): Promise<T> {
    const result = work.then(() => {
      if (closed) throw new Error('native dev engine is closed')
      return operation()
    })
    work = result.catch(() => {})
    return result
  }

  type AppModule = LoadedModule & { background?: readonly NativeBackgroundEntry[] }
  type Load = (id: string) => Promise<AppModule>
  type ResolveDependency = (
    specifier: string,
    importer: string,
    kind: string,
    optional: boolean,
  ) => string | undefined
  type ScannedSources = Map<string, ReturnType<typeof scanSource>>
  const moduleKeys = new Map<string, string>()
  // an answer holds for one load: an update loads its sources again
  const reusedModules = new WeakMap<
    Load,
    Map<string, Promise<CompiledModule | undefined>>
  >()

  function reuseModule(id: string, load: Load, resolveDependency: ResolveDependency) {
    let answers = reusedModules.get(load)
    if (!answers) reusedModules.set(load, (answers = new Map()))
    let reused = answers.get(id)
    if (!reused) {
      reused = (async () => {
        const source = await load(id)
        const { loader, contents, map } = source
        if (
          typeof contents !== 'string' ||
          (loader !== 'js' &&
            loader !== 'jsx' &&
            loader !== 'ts' &&
            loader !== 'tsx' &&
            loader !== 'json')
        )
          return
        const key = createHash('sha256')
          .update(JSON.stringify([compilerKey, loader, map]))
          .update(contents)
          .digest('hex')
        moduleKeys.set(id, key)
        const previous = cachedModule(previousModules[id], key)
        // resolve again so package exports and new platform files still take effect.
        if (
          !previous ||
          previous.imports.some(
            ({ path, kind, optional, target }) =>
              (resolveDependency(path, id, kind, optional) ?? null) !== target,
          )
        )
          return
        nextModules[id] = previous
        return {
          ...previous,
          id,
          deferred: deferredRoutes ? deferredDependencies(previous.imports) : new Set(),
          watchFiles: [
            ...(id.startsWith(virtualPrefix) ? [] : [id]),
            ...(source.watchFiles ?? []),
          ],
          watchDirectories: source.watchDirectories ?? [],
          background: source.background,
          aot: {
            id,
            contents,
            map,
            loader,
            format: previous.format,
            dependencies: previous.dependencies,
          },
        } satisfies CompiledModule
      })()
      answers.set(id, reused)
    }
    return reused
  }

  function scanInput(path: string, module: AppModule, contents: string) {
    const cached = scannedModuleInputs.get(module)
    if (cached?.contents === contents && cached.loader === module.loader)
      return cached.input
    return web
      ? runOxcInBackground({ operation: 'input', args: [path, contents, true] })
      : scanModuleInput(path, contents, false)
  }

  // statically finds the synchronously reachable graph so bun compiles it in one
  // batch; bun's metafile stays the authority for the edges it records
  async function reachable(
    files: string[],
    load: Load,
    resolveDependency: ResolveDependency,
    scannedSources: ScannedSources,
    compiled: ReadonlyMap<string, CompiledModule> = new Map(),
  ): Promise<string[]> {
    const seen = new Set(files)
    let failure: { error: unknown } | undefined
    async function dependencies(id: string) {
      if (compilerKey) {
        const reused = await reuseModule(id, load, resolveDependency)
        if (reused)
          return Object.values(reused.dependencies).filter(
            (id) => !reused.deferred.has(id),
          )
      }
      const module = await load(id)
      const { loader, contents } = module
      if (typeof contents !== 'string' || loader === 'json') return []
      const { source: scanned } = await scanInput(`module.${loader}`, module, contents)
      if (!scanned) return []
      if (web) scannedSources.set(id, scanned)
      return scanned.imports.flatMap(({ path: specifier, kind, typeOnly }) => {
        if (
          typeOnly ||
          kind === 'dynamic-import' ||
          specifier.startsWith('node:') ||
          nodeBuiltins.has(specifier)
        )
          return []
        // an unresolvable edge is left for bun's metafile pass to report
        const resolved = resolveDependency(specifier, id, kind, true)
        return resolved ? [resolved] : []
      })
    }
    async function visit(id: string): Promise<void> {
      try {
        const targets = await dependencies(id)
        if (failure) return
        await Promise.all(
          targets.map((target) => {
            if (
              target === '@one/refresh' ||
              (!failedUpdate && modules.has(target) && revisions.get(target) !== '') ||
              compiled.has(target) ||
              seen.has(target)
            )
              return
            seen.add(target)
            return visit(target)
          }),
        )
      } catch (error) {
        failure ??= { error }
      }
    }
    await Promise.all(files.map(visit))
    if (failure) throw failure.error
    return [...seen]
  }

  async function compile(
    files: string[],
    load: Load,
    scannedSources: ReadonlyMap<string, ReturnType<typeof scanSource>>,
    resolveDependency: ResolveDependency,
  ): Promise<CompiledModule[]> {
    const reused: CompiledModule[] = []
    if (compilerKey) {
      const candidates = await Promise.all(
        files.map((id) => reuseModule(id, load, resolveDependency)),
      )
      files = files.filter((_, index) => {
        const candidate = candidates[index]
        if (!candidate) return true
        reused.push(candidate)
        return false
      })
      if (!files.length) return reused
    }
    const output = join(cache, String(batch++))
    if (!buildInProcess) await mkdir(output, { recursive: true })
    try {
      const inputs = await Promise.all(
        files.map(async (id) => {
          const virtual = id.startsWith(virtualPrefix)
          const loaded = await load(id)
          const loader = loaded.loader
          if (
            loader !== 'js' &&
            loader !== 'jsx' &&
            loader !== 'ts' &&
            loader !== 'tsx' &&
            loader !== 'json'
          ) {
            throw new Error(
              `native loader ${loader} needs a compiler plugin that produces JavaScript: ${id}`,
            )
          }
          // stable paths preserve bun's refresh family ids across edits.
          const file = join(
            sources,
            `${createHash('sha256').update(id).digest('hex')}.${loader}`,
          )
          let scanned: ReturnType<typeof scanSource> | undefined
          if (web && loader !== 'json') {
            if (typeof loaded.contents !== 'string')
              throw new Error(`web source must be text: ${id}`)
            scanned = scannedSources.get(id)
            if (!scanned) {
              const result = await scanInput(file, loaded, loaded.contents)
              if (!result.source) throw new Error(result.error)
              scanned = result.source
            }
          }
          const syntax =
            scanned ??
            (loader !== 'json' &&
            typeof loaded.contents === 'string' &&
            loaded.contents.includes('await')
              ? (await scanInput(file, loaded, loaded.contents)).source
              : undefined)
          const hidden =
            syntax && typeof loaded.contents === 'string'
              ? hideTopLevelAwaits(id, loaded.contents, syntax)
              : undefined
          const bunContents = hidden?.toString() ?? loaded.contents
          if (!buildInProcess) await writeFile(file, bunContents)
          return {
            id,
            file,
            contents: loaded.contents,
            bunContents,
            hidden,
            get map() {
              return loaded.map
            },
            get bunMap() {
              if (!hidden) return loaded.map
              const source = virtual ? id : pathToFileURL(id).href
              return composeSourceMaps(
                hidden
                  .generateMap({ source, includeContent: true, hires: true })
                  .toString(),
                loaded.map,
              )
            },
            background: loaded.background,
            watchFiles: [...(virtual ? [] : [id]), ...(loaded.watchFiles ?? [])],
            watchDirectories: loaded.watchDirectories ?? [],
            scanned,
          }
        }),
      )
      const byFile = new Map(inputs.map((input) => [input.file, input]))
      const entrypoints = inputs.map(({ file }) => file)
      const sourceRoot = sources
      const external =
        options.platform === 'web'
          ? [
              './*',
              '../*',
              // `/*` reaches posix roots only; a windows import is reached by its own volume below
              '/*',
              'react-refresh/runtime',
              // bun can add createElement and jsx-runtime imports after scanning.
              'react',
              '*/jsx-runtime',
              '*/jsx-dev-runtime',
              ...new Set(
                inputs.flatMap(({ scanned }) =>
                  (scanned?.imports ?? []).flatMap(({ path }) =>
                    nodeBuiltins.has(path) ||
                    path.startsWith('node:') ||
                    path.startsWith('.')
                      ? []
                      : isAbsolute(path)
                        ? [path.slice(0, path.indexOf('/') + 1) + '*']
                        : [path],
                  ),
                ),
              ),
            ]
          : ['*']
      let metadata: ReturnType<typeof parseMetadata>
      let outputFiles: Map<string, Bun.BuildArtifact> | undefined
      if (buildInProcess) {
        const built = await buildInProcess({
          entrypoints,
          files: Object.fromEntries(
            inputs.map(({ file, bunContents }) => [file, bunContents]),
          ),
          root: sourceRoot,
          target: 'browser',
          format: 'cjs',
          external,
          reactFastRefresh,
          minify: !dev,
          sourcemap: 'external',
          metafile: true,
          define,
        })
        metadata = parseMetadata(built.metafile)
        outputFiles = new Map(
          built.outputs.map((artifact) => [resolve(output, artifact.path), artifact]),
        )
      } else {
        const buildOptions = [
          `--root=${sourceRoot}`,
          '--target=browser',
          '--format=cjs',
          ...external.map((item) => `--external=${item}`),
          ...(reactFastRefresh ? ['--react-fast-refresh'] : []),
          ...(!dev ? ['--production', '--minify'] : []),
          '--sourcemap=external',
          `--outdir=${output}`,
          ...Object.entries(define).map(([key, value]) => `--define=${key}=${value}`),
        ]
        const metafile = (batch: number) =>
          `--metafile=${join(output, `meta-${batch}.json`)}`
        const environment = bunEnvironment()
        const batches = commandLineBatches(
          [bun, 'build', ...buildOptions, metafile(entrypoints.length)],
          entrypoints,
          { platform: process.platform, environment },
        )
        const batchMetadata: ReturnType<typeof parseMetadata>[] = []
        for (const [index, batch] of batches.entries()) {
          await execute(bun, ['build', ...batch, ...buildOptions, metafile(index)], {
            cwd: buildCwd,
            env: environment,
            maxBuffer: 8 * 1024 * 1024,
            windowsHide: true,
          })
          batchMetadata.push(
            parseMetadata(
              JSON.parse(await readFile(join(output, `meta-${index}.json`), 'utf8')),
            ),
          )
        }
        metadata = {
          inputs: Object.fromEntries(
            batchMetadata.flatMap(({ inputs }) => Object.entries(inputs)),
          ),
          outputs: Object.fromEntries(
            batchMetadata.flatMap(({ outputs }) => Object.entries(outputs)),
          ),
        }
      }
      const mapRoot = buildInProcess ? metadataCwd : output
      const readOutput = (path: string) => {
        if (!outputFiles) return readFile(path, 'utf8')
        const artifact = outputFiles.get(path)
        if (!artifact) throw new Error('Bun omitted native build output: ' + path)
        return artifact.text()
      }
      const builtModules = await Promise.all(
        Object.entries(metadata.outputs).flatMap(([path, info]) => {
          if (!info.entryPoint) return []
          const sourceInput = byFile.get(resolve(metadataCwd, info.entryPoint))
          if (!sourceInput)
            throw new Error(`Bun returned an unknown native entry: ${info.entryPoint}`)
          const { id } = sourceInput
          const input = metadata.inputs[info.entryPoint]
          if (!input) throw new Error(`Bun omitted native entry metadata: ${id}`)
          return [
            (async () => {
              const outputFile = resolve(output, path)
              const [code, mapText] = await Promise.all([
                readOutput(outputFile),
                readOutput(outputFile + '.map'),
              ])
              let map = parseFlatSourceMap(JSON.parse(mapText))
              map.sources = map.sources.map((source) =>
                source === null ? null : pathToFileURL(resolve(mapRoot, source)).href,
              )
              const args: [string, string, boolean] = [outputFile, code, dev]
              const { emitted, required, imports, refreshDuplicates, calls } = web
                ? await runOxcInBackground({ operation: 'output', args })
                : scanModuleOutput(...args)
              const rewritten = new SourceEdits(code)
              if (sourceInput.hidden) restoreTopLevelAwaits(outputFile, code, rewritten)
              for (const { start, literal } of imports) {
                if (literal) rewritten.overwrite(start, start + 6, '__import')
                else if (!web) {
                  rewritten.overwrite(
                    start,
                    start + 6,
                    '((s) => Promise.reject(new Error("native dynamic import requires a literal specifier: " + String(s))))',
                  )
                }
              }
              const targets = new Map<string, { import?: string; require?: string }>()
              const resolutions: ResolvedImport[] = []
              for (const dependency of input.imports) {
                if (
                  (!dev || deferredRoutes) &&
                  !emitted.has(dependency.path) &&
                  !dependency.path.endsWith('/jsx-runtime')
                )
                  continue
                if (
                  options.platform === 'web' &&
                  (nodeBuiltins.has(dependency.path) ||
                    dependency.path.startsWith('node:'))
                )
                  continue
                const target = targets.get(dependency.path) ?? {}
                const kind = dependency.kind === 'require-call' ? 'require' : 'import'
                const optional =
                  kind === 'require' &&
                  emitted.has(dependency.path) &&
                  !required.has(dependency.path)
                const resolved = resolveDependency(
                  dependency.path,
                  id,
                  dependency.kind,
                  optional,
                )
                if (compilerKey || deferredRoutes)
                  resolutions.push({ ...dependency, optional, target: resolved ?? null })
                if (!resolved) continue
                target[kind] = resolved
                targets.set(dependency.path, target)
              }
              const dependencies: Record<string, string> = {}
              const conflicts = new Set<string>()
              for (const [specifier, target] of targets) {
                const selected = target.import ?? target.require
                if (!selected)
                  throw new Error(`Bun dependency has no target: ${specifier} in ${id}`)
                dependencies[specifier] = selected
                if (target.import && target.require && target.import !== target.require) {
                  conflicts.add(specifier)
                  dependencies[`\0require:${specifier}`] = target.require
                }
              }
              const inputUrl = pathToFileURL(sourceInput.file).href
              const source =
                map.sourcesContent?.[map.sources.indexOf(inputUrl)] ??
                sourceInput.contents
              let scanned: ReturnType<typeof scanSource> | undefined
              if (conflicts.size || input.format === 'esm') {
                if (typeof source !== 'string')
                  throw new Error(`Bun omitted native source content: ${id}`)
                scanned =
                  (source === sourceInput.contents && sourceInput.scanned) ||
                  scanSource(parseSync(id, source).program, web)
              }
              let trace: SourceMapTrace | undefined
              let outputLines: number[] | undefined
              let sourceLines: number[] | undefined
              const originalOffset = (start: number): number | null => {
                if (typeof source !== 'string') return null
                const lines = (outputLines ??= lineStarts(code))
                let lower = 0
                let upper = lines.length
                while (lower + 1 < upper) {
                  const middle = (lower + upper) >>> 1
                  if (lines[middle] <= start) lower = middle
                  else upper = middle
                }
                const position = (trace ??= new SourceMapTrace(map)).position(
                  lower,
                  start - lines[lower],
                )
                if (!position) return null
                const line = (sourceLines ??= lineStarts(source))[position.line]
                return line === undefined ? null : line + position.column
              }
              for (const { start, end } of refreshDuplicates) rewritten.remove(start, end)
              for (const call of calls) {
                switch (call.kind) {
                  case 'imported': {
                    if (!scanned?.unboundCalls.size) break
                    const offset = originalOffset(call.callee.start)
                    if (offset !== null && scanned.unboundCalls.has(offset)) {
                      rewritten.prependLeft(call.callee.start, '(0, ')
                      rewritten.appendLeft(call.callee.end, ')')
                    }
                    break
                  }
                  case 'interop': {
                    const { callee, mode, specifier } = call
                    if (specifier === undefined) {
                      if (web) break
                      throw new Error(`native interop needs a literal specifier: ${id}`)
                    }
                    const offset = originalOffset(call.start)
                    if (
                      offset === null ||
                      !scanned?.importRanges.some(
                        ({ start, end }) => offset >= start && offset < end,
                      )
                    )
                      break
                    if (targets.get(specifier)?.import) {
                      // bun's wrapper adds a default to esm namespaces without one.
                      rewritten.overwrite(
                        callee.start,
                        callee.end,
                        `(__isCommonJS(${JSON.stringify(specifier)}) ? ${callee.name} : (namespace) => namespace)`,
                      )
                    }
                    if (mode)
                      rewritten.overwrite(
                        mode.start,
                        mode.end,
                        web ? 'false' : `__isCommonJS(${JSON.stringify(specifier)})`,
                      )
                    break
                  }
                  case 'require': {
                    const { argument } = call
                    if (!argument) {
                      if (web) break
                      throw new Error(
                        `native require must have a literal specifier: ${id}`,
                      )
                    }
                    if (!conflicts.has(argument.value)) break
                    const offset = originalOffset(call.start)
                    if (offset === null) {
                      throw new Error(`Bun omitted native import/require origin: ${id}`)
                    }
                    if (
                      scanned?.requireRanges.some(
                        ({ start, end }) => offset >= start && offset < end,
                      )
                    ) {
                      rewritten.overwrite(
                        argument.start,
                        argument.end,
                        JSON.stringify(`\0require:${argument.value}`),
                      )
                    }
                  }
                }
              }
              let finalizeMap: (() => void) | undefined = () => {
                if (rewritten.hasChanged()) {
                  const changedMap = rewritten.generateMap({
                    source: outputFile,
                    includeContent: true,
                    hires: true,
                  })
                  map = remapSourceMap(changedMap.toString(), () => ({ map, file: '' }))
                }
                const source = id.startsWith(virtualPrefix) ? id : pathToFileURL(id).href
                map.sources = map.sources.map((path) =>
                  path === inputUrl ? source : path,
                )
                const inputMap = sourceInput.bunMap
                if (inputMap) {
                  const file = source === id ? pathToFileURL(root + '/').href : source
                  map = remapSourceMap(map, (path) =>
                    path === source ? { map: inputMap, file } : undefined,
                  )
                }
              }
              const format = input.format === 'esm' ? 'esm' : 'cjs'
              if (typeof sourceInput.contents !== 'string')
                throw new Error(`native source must be text: ${id}`)
              const result: CompiledModule = {
                id,
                topLevelAwait:
                  sourceInput.hidden !== undefined || (scanned?.topLevelAwait ?? false),
                code: rewritten.toString(),
                get map() {
                  finalizeMap?.()
                  finalizeMap = undefined
                  return map
                },
                dependencies,
                deferred: deferredRoutes ? deferredDependencies(resolutions) : new Set(),
                format,
                watchFiles: sourceInput.watchFiles,
                watchDirectories: sourceInput.watchDirectories,
                background: sourceInput.background,
                aot: {
                  id,
                  format,
                  get map() {
                    return sourceInput.map
                  },
                  contents: sourceInput.contents,
                  loader: sourceInput.file.endsWith('.json')
                    ? 'json'
                    : sourceInput.file.endsWith('.tsx')
                      ? 'tsx'
                      : sourceInput.file.endsWith('.ts')
                        ? 'ts'
                        : sourceInput.file.endsWith('.jsx')
                          ? 'jsx'
                          : 'js',
                  dependencies,
                },
              }
              const key = moduleKeys.get(id)
              if (key && !result.code.includes(basename(cache))) {
                compiledModules++
                const { code, map, format, topLevelAwait, dependencies } = result
                nextModules[id] = {
                  key,
                  code,
                  map,
                  format,
                  topLevelAwait,
                  dependencies,
                  imports: resolutions,
                }
              }
              return result
            })(),
          ]
        }),
      )
      return [...reused, ...builtModules]
    } finally {
      if (!buildInProcess) await removeRetrying(output, { recursive: true, force: true })
    }
  }

  function createLoad(files?: Set<string>): Load {
    const loads = new Map<string, Promise<AppModule>>()
    return (id) => {
      let loaded = loads.get(id)
      if (!loaded) {
        loaded = (async () => {
          const virtual = id.startsWith(virtualPrefix)
          if (!virtual) files?.add(id)
          const loadedModule = await pipeline(
            virtual ? id.slice(virtualPrefix.length) : id,
            virtual,
          )
          const module =
            virtual || web ? loadedModule : preserveAmbientClassFields(id, loadedModule)
          if (virtual || !['ios', 'android', 'macos'].includes(options.platform))
            return module
          const split = await extractNativeBackground(module, id, root, {
            bundleForDev: dev ? bundleBackgroundWorkers : undefined,
          })
          if (!split) return module
          return { ...split.module, background: split.entries }
        })()
        loads.set(id, loaded)
      }
      return loaded
    }
  }

  async function collect(
    files: string[],
    resolveModule = createGraphResolver(),
    load = createLoad(),
  ): Promise<Map<string, CompiledModule>> {
    const resolutions = new Map<string, Map<string, string>>()
    const resolveDependency: ResolveDependency = (
      specifier,
      importer,
      kind,
      optional,
    ) => {
      let imports = resolutions.get(importer)
      if (!imports) resolutions.set(importer, (imports = new Map()))
      const key = `${kind}:${specifier}`
      const cached = imports.get(key)
      if (cached !== undefined) return cached
      const target = resolveModule(specifier, importer, kind, optional)
      if (target !== undefined) imports.set(key, target)
      return target
    }
    const staged = new Map<string, CompiledModule>()
    const scannedSources: ScannedSources = new Map()
    let pending = await reachable(files, load, resolveDependency, scannedSources)
    while (pending.length) {
      const compiled = await compile(pending, load, scannedSources, resolveDependency)
      for (const module of compiled) staged.set(module.id, module)
      // an edge only bun saw, such as a literal import() the app reaches
      // synchronously, opens a graph the scan did not cover: scan it whole so
      // it compiles in one more batch rather than one batch per level
      pending = await reachable(
        [
          ...new Set(
            compiled.flatMap((module) =>
              Object.values(module.dependencies).filter((id) => !module.deferred.has(id)),
            ),
          ),
        ].filter(
          (id) =>
            id !== '@one/refresh' &&
            (failedUpdate !== undefined || !modules.has(id)) &&
            !staged.has(id),
        ),
        load,
        resolveDependency,
        scannedSources,
        staged,
      )
    }
    // the scan may pick up edges bun drops (unused imports in release builds)
    const used = new Map<string, CompiledModule>()
    const visit = (id: string) => {
      const module = staged.get(id)
      if (!module || used.has(id)) return
      used.set(id, module)
      for (const dependency of Object.values(module.dependencies))
        if (!module.deferred.has(dependency)) visit(dependency)
    }
    for (const id of files) visit(id)
    return used
  }

  async function bundleBackgroundWorkers(entries: NativeBackgroundEntry[]) {
    const resolveModule = createGraphResolver()
    const sources = new Map<string, LoadedModule>()
    const importers = new Map<string, string>()
    const virtualIds = new Set<string>()
    const dependencies = new Set<string>()
    for (const { file, name, importer, module } of entries) {
      const isolated = `${file}.${module.loader}`
      importers.set(isolated, importer)
      sources.set(isolated, module)
      sources.set(file, {
        loader: 'js',
        contents: backgroundWorkerSource(isolated, name),
      })
    }
    const worker: CompilerPlugin = {
      name: 'one:native-background',
      resolve(specifier, importer, _environment, kind) {
        if (sources.has(specifier) && (!importer || sources.has(importer)))
          return { kind: 'virtual', id: specifier }
        const origin =
          importers.get(importer) ??
          (virtualIds.has(importer) ? virtualPrefix + importer : importer)
        const target = resolveModule(
          specifier,
          origin,
          kind === 'require'
            ? 'require-call'
            : kind === 'dynamic-import'
              ? kind
              : 'import-statement',
        )
        if (!target.startsWith(virtualPrefix)) {
          if (dev) dependencies.add(target)
          return { kind: 'file', path: target }
        }
        const id = target.slice(virtualPrefix.length)
        virtualIds.add(id)
        return { kind: 'virtual', id }
      },
      load: {
        filter: /^one-background-/,
        run: (id, _environment, kind) =>
          kind === 'virtual' ? sources.get(id) : undefined,
      },
    }
    const host = createBunPlugin(
      [
        worker,
        ...plugins.filter((plugin) => plugin.name !== 'one:web-css'),
        createServerCss(),
        {
          name: 'one:native-background-dependencies',
          transform: {
            filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
            async run(module, id, _environment, kind) {
              if (kind === 'file' && (await extractNativeBackground(module, id, root)))
                throw new Error(
                  `[one background] ${id}: a worker cannot import a background function module`,
                )
            },
          },
        },
      ],
      environment,
    )
    const result = await Bun.build({
      entrypoints: entries.map(({ file }) => file),
      root,
      target: 'browser',
      format: 'iife',
      naming: { entry: '[name].[ext]' },
      sourcemap: dev ? 'external' : 'none',
      minify: true,
      env: 'disable',
      define,
      plugins: [host.plugin],
    })
    if (!result.success)
      throw new AggregateError(result.logs, 'native background worker build failed')
    // bun's sourcemap pointers can refer to another artifact in a multi-entry build.
    const outputs = new Map(result.outputs.map((output) => [output.path, output]))
    const workers = new Map<string, string>()
    for (const output of result.outputs) {
      if (output.kind === 'sourcemap' || output.type.startsWith('text/css')) continue
      const file = basename(output.path)
      if (output.kind !== 'entry-point' || !sources.has(file))
        throw new Error(
          `Bun returned an unexpected background worker artifact: ${output.path}`,
        )
      if (!dev) {
        workers.set(file, await output.text())
        continue
      }
      const sourceMap = outputs.get(`${output.path}.map`)
      if (!sourceMap)
        throw new Error(
          `Bun returned an unexpected background worker artifact: ${output.path}`,
        )
      const map = host.mapOutput(await sourceMap.json(), output.path)
      const inline = Buffer.from(JSON.stringify(map)).toString('base64')
      workers.set(
        file,
        `${await output.text()}\n//# sourceMappingURL=data:application/json;base64,${inline}\n`,
      )
    }
    if (workers.size !== entries.length)
      throw new Error('Bun omitted a native background worker entry')
    return {
      workers,
      watchFiles: [...dependencies, ...host.watchFiles.values()].flat(),
      watchDirectories: [...host.watchDirectories.values()].flat(),
    }
  }

  function syncDirectory(directory: string) {
    if (!directoryOwners.has(directory)) return
    const next = watchRevision(directory)
    if (next === directoryListings.get(directory)) return
    directoryListings.set(directory, next)
    for (const id of directoryOwners.get(directory) ?? []) dirty.add(id)
  }

  // a bundle request can beat delivery of the filesystem events for the same edit.
  function flushWatchedUpdates() {
    for (const directory of directoryListings.keys()) syncDirectory(directory)
    for (const file of revisions.keys()) markChanged(file)
    clearTimeout(scheduled)
    scheduled = undefined
    if (!dirty.size) return
    // resolve deleted modules through their importers: the same edit can remove the edge.
    const removed = new Set(
      [...dirty].filter((id) => id !== entry && revisions.get(id) === ''),
    )
    if (removed.size) {
      for (const { id, dependencies } of modules.values())
        if (Object.values(dependencies).some((target) => removed.has(target)))
          dirty.add(id)
      for (const id of removed) dirty.delete(id)
    }
    const changed = [...dirty]
    dirty.clear()
    if (waitingUpdate) {
      for (const id of removed) waitingUpdate.changed.delete(id)
      for (const id of changed) waitingUpdate.changed.add(id)
      // what it compiled ahead may be older than this save
      waitingUpdate.ahead = undefined
      return
    }
    options.onUpdate?.({ type: 'building' })
    void update(changed).catch((error: unknown) => {
      options.onUpdate?.({
        type: 'error',
        message: error instanceof Error ? error.message : String(error),
      })
    })
  }

  function reconcileWatchers() {
    if (closed) return
    watchOwners = new Map()
    directoryOwners = new Map()
    deferredModules = new Set()
    for (const module of modules.values()) {
      for (const dependency of module.deferred) deferredModules.add(dependency)
      for (const file of module.watchFiles) {
        const owners = watchOwners.get(file) ?? new Set<string>()
        owners.add(module.id)
        watchOwners.set(file, owners)
      }
      for (const directory of module.watchDirectories) {
        const owners = directoryOwners.get(directory) ?? new Set<string>()
        owners.add(module.id)
        directoryOwners.set(directory, owners)
      }
    }
    if (failedUpdate) {
      const retry = new Set([entry])
      for (const file of failedUpdate.files)
        if (!watchOwners.has(file) && watchStat(dirname(file))?.isDirectory())
          watchOwners.set(file, retry)
      for (const directory of failedUpdate.directories)
        directoryOwners.set(
          directory,
          new Set([...(directoryOwners.get(directory) ?? []), entry]),
        )
    }
    if (options.platform === 'web' && options.watch === false) return
    for (const file of revisions.keys())
      if (!watchOwners.has(file)) revisions.delete(file)
    for (const file of watchOwners.keys())
      if (
        file.startsWith(root + '/') &&
        !file.includes('/node_modules/') &&
        !revisions.has(file)
      )
        revisions.set(file, watchRevision(file))
    const directories = new Set(
      [
        ...[...watchOwners.keys()].map((file) => dirname(file)),
        ...directoryOwners.keys(),
      ].filter((directory) => !isBunEmbedded(directory)),
    )
    for (const directory of directoryListings.keys())
      if (!directoryOwners.has(directory)) directoryListings.delete(directory)
    for (const directory of directoryOwners.keys())
      if (!directoryListings.has(directory))
        directoryListings.set(directory, watchRevision(directory))
    // on macOS, opening or closing any fs.watch restarts Bun's process-wide FSEvents stream
    // and drops events for sibling watchers, so keep one recursive watcher per root
    if (process.platform === 'darwin' && !rootWatcher) {
      rootWatcher = watch(root, { recursive: true }, (_, filename) => {
        if (filename) {
          const changed = modulePath(resolve(root, filename.toString()))
          syncDirectory(dirname(changed))
          syncDirectory(changed)
          markChanged(changed)
        } else {
          for (const directory of directoryListings.keys()) syncDirectory(directory)
          for (const file of revisions.keys()) markChanged(file)
        }
        if (dirty.size && !scheduled) scheduled = setTimeout(flushWatchedUpdates, 0)
      })
    }
    const perDirectory = new Set(
      rootWatcher
        ? [...directories].filter((directory) => !underRoot(directory))
        : directories,
    )
    for (const [directory, watcher] of watchers) {
      if (!perDirectory.has(directory)) {
        watcher.close()
        watchers.delete(directory)
      }
    }
    for (const directory of perDirectory) {
      if (watchers.has(directory)) continue
      const watcher = watchFolder(directory, (_, filename) => {
        const changed = filename ? resolve(directory, filename) : undefined
        syncDirectory(directory)
        if (changed) markChanged(changed)
        else
          for (const file of watchOwners.keys())
            if (dirname(file) === directory) markChanged(file)
        if (dirty.size && !scheduled) scheduled = setTimeout(flushWatchedUpdates, 0)
      })
      watchers.set(directory, watcher)
    }
    // macos fsevents attaches asynchronously in bun and can drop edits silently
    if (process.platform === 'darwin') {
      if ((rootWatcher || watchers.size) && !watcherSweep) scheduleWatcherSweep()
      else if (!rootWatcher && !watchers.size && watcherSweep) {
        clearTimeout(watcherSweep)
        watcherSweep = undefined
      }
    }
  }

  function serialize(
    kind: 'bundle' | 'update' | `route-${string}`,
    prefix: string,
    definitions: CompiledModule[],
    suffix: string,
    compactIds?: ReadonlyMap<string, string>,
  ): NativeBundle {
    let code = prefix
    for (const module of definitions) {
      let browserOrdinal = ''
      if (deferredRoutes) {
        let ordinal = ordinals.get(module.id)
        if (ordinal === undefined) {
          ordinal = ordinals.size
          ordinals.set(module.id, ordinal)
        }
        browserOrdinal = `ordinal:${ordinal},`
      }
      const id = compactIds?.get(module.id) ?? module.id
      const dependencies = compactIds
        ? Object.fromEntries(
            Object.entries(module.dependencies).map(([specifier, target]) => [
              specifier,
              compactIds.get(target) ?? target,
            ]),
          )
        : module.dependencies
      const header = `{id:${JSON.stringify(id)},format:${JSON.stringify(module.format)},dependencies:${JSON.stringify(dependencies)},${browserOrdinal}${module.topLevelAwait ? 'factory:async function' : 'factory:function'}(module,exports,require,$RefreshReg$,$RefreshSig$,__filename,__dirname,__import,__isCommonJS){\n`
      code += header
      code += `${module.code}\n}},\n`
    }
    code += suffix
    const sourceUrl = dev
      ? `one-native://${epoch}/${sequence}/${kind}.js`
      : 'one-native://release/bundle.js'
    code += `\n//# sourceURL=${sourceUrl}\n`
    let map: string | undefined
    const bundle: NativeBundle = {
      code,
      get map() {
        if (map !== undefined) return map
        let line = prefix.split('\n').length
        return (map = JSON.stringify({
          version: 3,
          sections: definitions.map((module) => {
            const offset = { line, column: 0 }
            line += module.code.split('\n').length + 2
            return { offset, map: module.map }
          }),
        }))
      },
      revision: { epoch, sequence },
    }
    if (options.platform !== 'web') maps.set(sourceUrl, bundle.map)
    return bundle
  }

  await mkdir(cache, { recursive: true })
  await mkdir(sources, { recursive: true })
  const runtimeEntry = join(cache, 'runtime-entry.ts')
  const clientPath = frameworkModule('packages/one-native-engine/src/client')
  let runtime: string
  try {
    const loaderPath = frameworkModule('packages/one-native-engine/src/moduleLoader')
    const reactDevtools = dev ? options.reactDevtools : undefined
    const devtools = reactDevtools
      ? `import { initialize, connectToDevTools } from ${JSON.stringify(reactDevtools)};
initialize();
let devtoolsConnected = false;
globalThis.__oneConnectReactDevTools = () => {
  if (devtoolsConnected) return;
  devtoolsConnected = true;
  const url = new URL(globalThis.__oneNativeHost.bundleURL);
  connectToDevTools({ host: url.hostname });
};
`
      : ''
    await writeFile(
      runtimeEntry,
      dev
        ? `import {createNativeRuntime,refreshRuntime} from ${JSON.stringify(runtimePath)};\nimport {connectNativeDevServer} from ${JSON.stringify(clientPath)};\n${devtools}${options.platform === 'web' ? 'globalThis.__oneNativeHost={reload:()=>location.reload(),error:(message)=>console.error(message)};\n' : ''}globalThis.__oneNative=createNativeRuntime(refreshRuntime,${JSON.stringify(options.platform === 'web' ? resolve(root, options.refreshRouteRoot) : undefined)},${JSON.stringify(options.deferredRouteUrl)});\nglobalThis.__oneNativeConnect=connectNativeDevServer;\n`
        : `import {createModuleLoader} from ${JSON.stringify(loaderPath)};\nglobalThis.__oneNativeRelease=createModuleLoader(null);\n`,
    )
    const nodeEnv = JSON.stringify(dev ? 'development' : 'production')
    if (buildInProcess) {
      const result = await buildInProcess({
        entrypoints: [runtimeEntry],
        target: 'browser',
        format: 'iife',
        define: { 'process.env.NODE_ENV': nodeEnv },
        minify: !dev,
      })
      const output = result.outputs.find(({ kind }) => kind === 'entry-point')
      if (!output) throw new AggregateError(result.logs, 'One runtime build failed')
      runtime = await output.text()
    } else {
      const runtimeOutput = join(cache, 'runtime.js')
      await execute(
        bun,
        [
          'build',
          runtimeEntry,
          '--target=browser',
          '--format=iife',
          `--define=process.env.NODE_ENV=${nodeEnv}`,
          ...(!dev ? ['--minify'] : []),
          `--outfile=${runtimeOutput}`,
        ],
        { cwd: root, env: bunEnvironment() },
      )
      runtime = await readFile(runtimeOutput, 'utf8')
    }
    if (reactDevtools)
      runtime = `((window, self) => {\n${runtime}\n})(globalThis, globalThis);\n`
    for (const [id, module] of await collect([entry], bootstrapResolver))
      modules.set(id, module)
    if (compilerKey && compiledModules) {
      const receipt = join(cache, 'ios-modules.json')
      const active = Object.fromEntries(
        Object.entries(nextModules).filter(([id]) => modules.has(id)),
      )
      await writeFile(receipt, JSON.stringify(active))
      await rename(receipt, moduleReceipt)
    }
  } catch (error) {
    await removeRetrying(cache, { recursive: true, force: true })
    throw error
  }
  if (dev) reconcileWatchers()

  async function update(changed: string[]): Promise<NativeBundle> {
    let ahead: typeof preparedUpdate
    if (
      options.platform === 'web' &&
      compilingRoutes &&
      !pendingUpdates &&
      changed.every((id) => modules.has(id))
    ) {
      ahead = compile(
        [...new Set(changed)],
        createLoad(),
        new Map(),
        createGraphResolver(),
      ).catch(() => undefined)
      preparedUpdate = ahead
    }
    pendingUpdates++
    const waiting = { changed: new Set(changed), ahead }
    waitingUpdate = waiting
    return enqueue(async () => {
      if (waitingUpdate === waiting) waitingUpdate = undefined
      const compiled = await waiting.ahead
      let staged: Map<string, CompiledModule>
      if (
        compiled &&
        compiled.every((module) =>
          Object.values(module.dependencies).every(
            (id) => id === '@one/refresh' || module.deferred.has(id) || modules.has(id),
          ),
        )
      ) {
        staged = new Map(compiled.map((module) => [module.id, module]))
      } else {
        // after a failed edit, any of its inputs may have changed or left the graph.
        const roots = failedUpdate
          ? [entry]
          : [
              ...new Set(
                [...waiting.changed].map((id) =>
                  modules.has(id) ? id : resolve(root, id),
                ),
              ),
            ]
        const files = web ? undefined : new Set<string>()
        const directories = web ? undefined : new Set<string>()
        try {
          staged = await collect(
            roots,
            createGraphResolver(directories),
            createLoad(files),
          )
        } catch (error) {
          if (files && directories) {
            failedUpdate = { files, directories, error }
            reconcileWatchers()
          }
          throw error
        }
      }
      const updated = [...staged.values()]
      // the retry after a failed edit recollects the whole graph; the client still runs
      // the last applied revision, so it needs only what differs from it
      const sent = failedUpdate
        ? updated.filter((module) => {
            const previous = modules.get(module.id)
            return (
              !previous ||
              previous.code !== module.code ||
              !sameList(
                Object.values(previous.dependencies),
                Object.values(module.dependencies),
              )
            )
          })
        : updated
      const graphChanged = updated.some((module) => {
        const previous = modules.get(module.id)
        return (
          !previous ||
          !sameList(
            Object.values(previous.dependencies),
            Object.values(module.dependencies),
          ) ||
          !sameList(previous.watchFiles, module.watchFiles) ||
          !sameList(previous.watchDirectories, module.watchDirectories) ||
          previous.deferred.size !== module.deferred.size ||
          !previous.deferred.isSubsetOf(module.deferred)
        )
      })
      for (const module of updated) modules.set(module.id, module)
      const removed: string[] = []
      if (graphChanged) {
        const reachable = new Set<string>()
        const visit = (id: string) => {
          if (reachable.has(id) || id === '@one/refresh') return
          reachable.add(id)
          for (const dependency of Object.values(modules.get(id)?.dependencies ?? {}))
            visit(dependency)
        }
        visit(entry)
        for (const id of modules.keys()) {
          if (!reachable.has(id)) {
            modules.delete(id)
            removed.push(id)
          }
        }
      }
      if (graphChanged || failedUpdate) {
        failedUpdate = undefined
        reconcileWatchers()
      }
      sequence += 1
      const revision: Revision = { epoch, sequence }
      const bundle = serialize(
        'update',
        `globalThis.__oneNative.apply(${JSON.stringify(revision)},[\n`,
        sent.filter(({ id }) => modules.has(id)),
        `],${JSON.stringify(removed)});\n`,
      )
      if (!closed) {
        if (
          options.rebuildNativeHost &&
          sent.some(({ id }) => id.endsWith('.swift') || id.endsWith('.kt'))
        )
          await options.rebuildNativeHost()
        else options.onUpdate?.({ type: 'update', bundle })
      }
      return bundle
    }).finally(async () => {
      if (waitingUpdate === waiting) waitingUpdate = undefined
      if (ahead) {
        await ahead
        preparedUpdate = undefined
      }
      pendingUpdates--
    })
  }

  async function compileRoutes(ids: readonly string[]) {
    const pending = ids.filter((id) => deferredModules.has(id) && !modules.has(id))
    if (!pending.length) return
    compilingRoutes = true
    try {
      for (const [id, module] of await collect(pending)) modules.set(id, module)
      reconcileWatchers()
    } finally {
      compilingRoutes = false
    }
  }

  const pendingRouteRequests = new Set<{
    id: string
    epoch: string | null
    sequence: string | null
  }>()

  return {
    update,
    async waitForUpdates() {
      if (scheduled) flushWatchedUpdates()
      // a file saved while this waits goes into an update behind the one it waits for
      let awaited: Promise<unknown> | undefined
      while (pendingUpdates && awaited !== work) {
        awaited = work
        await work
      }
    },
    prepareRoutes(ids: readonly string[]) {
      return enqueue(() => compileRoutes(ids))
    },
    // every module a deferred import reaches, so a native link set sees what routes use
    prepareAllRoutes() {
      return enqueue(async () => {
        const tried = new Set<string>()
        for (;;) {
          const pending = [...deferredModules].filter(
            (id) => !modules.has(id) && !tried.has(id),
          )
          if (!pending.length) return
          for (const id of pending) tried.add(id)
          await compileRoutes(pending)
        }
      })
    },
    routeBundle(
      id: string,
      requestedEpoch: string | null,
      requestedSequence: string | null,
      installed: string | null,
    ) {
      const request = { id, epoch: requestedEpoch, sequence: requestedSequence }
      pendingRouteRequests.add(request)
      return enqueue<NativeBundle | { stale: Revision } | undefined>(async () => {
        if (requestedEpoch !== epoch || requestedSequence !== String(sequence))
          return { stale: { epoch, sequence } }
        if (!deferredModules.has(id)) return undefined
        if (!modules.has(id)) {
          // give concurrent browser requests one turn to join the compile
          await new Promise<void>((resolve) => setTimeout(resolve, 0))
          const batch = new Set([id])
          for (const other of pendingRouteRequests) {
            if (
              other.epoch === requestedEpoch &&
              other.sequence === requestedSequence &&
              deferredModules.has(other.id) &&
              !modules.has(other.id)
            ) {
              batch.add(other.id)
            }
          }
          try {
            await compileRoutes([...batch])
          } catch (error) {
            if (batch.size === 1) throw error
            // keep a broken import from failing unrelated requests
            await compileRoutes([id])
          }
        }
        const definitions = new Map<string, CompiledModule>()
        function visit(path: string) {
          const module = modules.get(path)
          if (!module || definitions.has(path)) return
          definitions.set(path, module)
          for (const dependency of Object.values(module.dependencies))
            if (!module.deferred.has(dependency)) visit(dependency)
        }
        visit(id)
        const known = Buffer.from(installed ?? '', 'base64')
        const revision = { epoch, sequence }
        const name = createHash('sha256').update(id).digest('hex').slice(0, 16)
        return serialize(
          `route-${name}`,
          `globalThis.__oneNative.register(${JSON.stringify(revision)},[\n`,
          [...definitions.values()].filter(({ id }) => {
            const ordinal = ordinals.get(id)
            return ordinal === undefined || !(known[ordinal >> 3] & (1 << (ordinal & 7)))
          }),
          ']);\n',
        )
      }).finally(() => pendingRouteRequests.delete(request))
    },
    getAotGraph: () =>
      enqueue(() =>
        applyRegisteredAotSources({
          entry,
          modules: [...modules.values()].map(({ aot }) => aot),
          define,
        }),
      ),
    getSourceMap: (sourceUrl: string) => maps.get(sourceUrl),
    revision: () => enqueue(async () => ({ epoch, sequence })),
    moduleIds: () =>
      enqueue(async () => {
        const visited = new Set<string>()
        const ordered: string[] = []
        const pending: { id: string; expanded: boolean }[] = [
          { id: entry, expanded: false },
        ]
        while (pending.length) {
          const { id, expanded } = pending.pop()!
          if (expanded) {
            ordered.push(id)
            continue
          }
          if (visited.has(id)) continue
          visited.add(id)
          const module = modules.get(id)
          if (!module) continue
          pending.push({ id, expanded: true })
          for (const dependency of Object.values(module.dependencies).reverse()) {
            pending.push({ id: dependency, expanded: false })
          }
        }
        return ordered
      }),
    getBundle() {
      if (dev) flushWatchedUpdates()
      return enqueue(async () => {
        if (failedUpdate) throw failedUpdate.error
        const entries = [...modules.values()]
          .flatMap((module) => module.background ?? [])
          .sort((a, b) => a.file.localeCompare(b.file))
        const workerEntries = entries.length
          ? (await bundleBackgroundWorkers(entries)).workers
          : undefined
        const definitions = [...modules.values()]
        let compactIds: Map<string, string> | undefined
        let bundleEntry = entry
        if (!dev && !deferredRoutes) {
          // compact production module ids so release bundles drop ~1 MB of host paths
          const kept = new Set(
            definitions
              .filter((module) => /\b(?:__filename|__dirname)\b/.test(module.code))
              .map((module) => module.id),
          )
          compactIds = new Map()
          let nextId = 0
          for (const module of definitions) {
            if (kept.has(module.id)) continue
            let id = (nextId++).toString(36)
            while (kept.has(id)) id = (nextId++).toString(36)
            compactIds.set(module.id, id)
          }
          bundleEntry = compactIds.get(entry) ?? entry
        }
        const bundle = serialize(
          'bundle',
          dev
            ? `${runtime}\nglobalThis.__oneNative.start(${JSON.stringify({ epoch, sequence })},[\n`
            : `${runtime}\nglobalThis.__oneNativeRelease.start([\n`,
          definitions,
          `],${JSON.stringify(bundleEntry)});\n${hotUrl ? `globalThis.__oneNativeConnect(${JSON.stringify(hotUrl)},globalThis.__oneNative,globalThis.__oneNativeHost,${JSON.stringify(options.platform === 'web' ? 'web' : 'native')});\n` : ''}`,
          compactIds,
        )
        return workerEntries ? { ...bundle, workerEntries } : bundle
      })
    },
    getModuleSource: (embeddedModule: (id: string) => string | undefined) =>
      enqueue(async () => {
        if (embeddedModule(entry))
          throw new Error('the module source entry must be interpreted')
        const source = new Map<string, CompiledModule>()
        const imports = new Map<string, 'esm' | 'cjs'>()
        const pending = [entry]
        while (pending.length) {
          const id = pending.pop()!
          if (source.has(id)) continue
          const module = modules.get(id)
          if (!module) throw new Error(`native update module is missing: ${id}`)
          const embedded = embeddedModule(id)
          if (embedded) {
            imports.set(embedded, module.format)
            continue
          }
          if (module.background?.length)
            throw new Error(
              `[one background] ${id}: adding a worker requires a new iOS build`,
            )
          source.set(id, {
            ...module,
            dependencies: Object.fromEntries(
              Object.entries(module.dependencies).map(([specifier, target]) => [
                specifier,
                embeddedModule(target) ?? target,
              ]),
            ),
          })
          pending.push(...Object.values(module.dependencies))
        }
        const bundle = serialize(
          'bundle',
          '(start) => start([\n',
          [...source.values()],
          `],${JSON.stringify(entry)})`,
        )
        return { ...bundle, imports: Object.fromEntries(imports) }
      }),
    async close() {
      closed = true
      clearTimeout(scheduled)
      scheduled = undefined
      clearTimeout(watcherSweep)
      watcherSweep = undefined
      rootWatcher?.close()
      rootWatcher = undefined
      for (const watcher of watchers.values()) watcher.close()
      await work
      await preparedUpdate
      await removeRetrying(cache, { recursive: true })
    },
  }
}

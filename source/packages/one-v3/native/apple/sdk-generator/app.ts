import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, join } from 'node:path'
import { generation } from '../sdk-generation.json'
import { cLinkageSwiftFlags, writeCLinkageModules } from './c-linkage'
import { readSdkCacheRecord, sdkTableRevision, writeSdkCacheRecord } from './cache'
import {
  emitModule,
  entryUsrs,
  type EmitOptions,
  type Entry,
  type ModuleOutput,
} from './emit'
import { emitFacade } from './emit-ts'
import {
  generateModule,
  learnImplementationDetails,
  prepare,
  rejected,
  typecheck,
  withImports,
} from './generate'
import {
  extractGraphs,
  graphCacheRevision,
  loadGraph,
  sdkModules,
  sdkPath,
  sdkVersion,
} from './graph'
import { appleSdkTargets, frameworkFlag, type AppleSdkPlatform } from './target'

// native consumers compiling cached tables need the same import policy as
// the pod. write support into their build directory, never into the sdk cache.
export function writeSdkNativeSupport(dir: string, sdkRoot = sdkPath()) {
  const moduleMap = writeCLinkageModules(dir, sdkRoot)
  return {
    generation,
    swiftFlags: cLinkageSwiftFlags(moduleMap, sdkRoot),
  }
}

// SDK-specific compiler outputs stay separate. the wire generation identifies
// the generator/runtime; signature-based symbol ids remain stable across SDKs.
function cacheDir(platform: AppleSdkPlatform) {
  const version = sdkVersion(platform)
  const cacheKey = createHash('sha256')
    .update(version)
    .update(generation)
    // the swift a table compiles to, which changes without changing the wire
    .update('gated-frameworks')
    .update(platform)
    .update(sdkTableRevision())
    .digest('hex')
    .slice(0, 16)
  const dir = join(homedir(), '.cache', 'one', 'sdk-bindings', `${version}-${cacheKey}`)
  mkdirSync(dir, { recursive: true })
  return { dir, generation }
}

// `modules` names the frameworks declaring the types every app's entries pass
export type Cached = {
  entries: Omit<Entry, 'swift'>[]
  skipped: ModuleOutput['skipped']
  modules: string[]
  exclusions: [string, string][]
  // modules the compiler wants imported through a public parent, with that parent
  imports: [string, string][]
  warm?: string[]
}

export type SdkLinkSelection = {
  entries: ReadonlyMap<string, ReadonlySet<number>>
  protocols: ReadonlySet<string>
}

// one generation per framework writes its swift table, its typescript facade
// and a manifest. the facade calls the table by entry id, so both always come
// from the same generation. a process shares one cache, so frameworks loaded
// together share the sdk index and each generates once.
const caches = new Map<AppleSdkPlatform, ReturnType<typeof openCache>>()

export function sdkCache(platform: AppleSdkPlatform) {
  let cache = caches.get(platform)
  if (!cache) {
    cache = openCache(platform)
    caches.set(platform, cache)
  }
  return cache
}

function openCache(platform: AppleSdkPlatform) {
  const { domain, sdks } = appleSdkTargets[platform]
  const known = new Set(sdkModules(sdkPath(sdks[0].sdk)))
  const { dir: cache, generation } = cacheDir(platform)
  // the name the runtime finds a framework's table by, so a facade from one
  // generation fails loudly against an app built from another
  const tableName = (module: string) =>
    `${module}_${platform === 'ios' ? '' : platform + '_'}${generation}`
  const tableFile = (module: string) => join(cache, `OneSDK_${module}.swift`)
  const typesFile = (module: string) => join(cache, `OneSDK_${module}.types.swift`)
  const facadeFile = (module: string) => join(cache, `${module}.ts`)
  const manifest = (module: string) => join(cache, `OneSDK_${module}.json`)

  // the extractor's error for each module it could not load, so a module
  // without a graph reports why instead of only that its graph is missing
  const extractionErrors = new Map<string, string>()
  let prepared: Promise<ReturnType<typeof prepare>> | undefined
  let graphRevision: string | undefined
  const ready = () =>
    (prepared ??= extractGraphs([...known], { platform }).then(({ failed }) => {
      for (const { module, error } of failed) extractionErrors.set(module, error)
      const result = prepare(platform)
      graphRevision = result.graphRevision
      return result
    }))

  const generate = async (
    module: string,
    log: (message: string) => void,
  ): Promise<void> => {
    if (!known.has(module)) {
      throw new Error(
        `[one] one/${platform}/${module} names no framework in the ${domain} ${sdkVersion(platform)} SDK`,
      )
    }
    if (
      !existsSync(manifest(module)) ||
      !existsSync(tableFile(module)) ||
      !existsSync(facadeFile(module))
    ) {
      log(`[one] generating ${domain} bindings for ${module}`)
      // concurrent prebuilds share this cache: each generates and typechecks in
      // its own directory and publishes by rename, with the manifest last
      const work = join(cache, `.work-${process.pid}-${module}`)
      mkdirSync(work, { recursive: true })
      try {
        const result = await generateModule(module, await ready(), work, {
          table: tableName(module),
          platform,
        })
        if (!result) {
          const error = extractionErrors.get(module)
          throw new Error(
            `[one] no symbol graph for ${module}${error ? `: swift-symbolgraph-extract failed: ${error}` : ''}`,
          )
        }
        if (result.errors.length)
          throw new Error(
            `[one] ${module} bindings do not compile:\n${result.errors.join('\n')}`,
          )
        const { entries, skipped } = result.output
        const { bridge } = await ready()
        const modules = new Set(
          entries.flatMap((entry) =>
            entryUsrs(entry).map((usr) => bridge.index.get(usr)?.module ?? ''),
          ),
        )
        modules.delete('')
        modules.delete(module)
        for (const gated of result.output.gated) modules.delete(gated)
        const cached: Cached = {
          entries: entries.map(({ swift, ...e }) => e),
          skipped,
          modules: [...modules].sort(),
          exclusions: [...result.exclude],
          imports: [...result.imports],
          warm: result.warm && [...result.warm].sort(),
        }
        writeFileSync(
          join(work, 'facade.ts'),
          emitFacade(
            {
              module,
              platform,
              table: tableName(module),
              entries: cached.entries,
              skipped,
            },
            bridge,
          ),
        )
        writeFileSync(join(work, 'manifest.json'), JSON.stringify(cached))
        renameSync(result.file, tableFile(module))
        renameSync(join(work, 'facade.ts'), facadeFile(module))
        renameSync(join(work, 'manifest.json'), manifest(module))
      } finally {
        rmSync(work, { recursive: true, force: true })
      }
    }
  }
  const generated = new Map<string, Promise<void>>()
  const ensure = (module: string, log: (message: string) => void) => {
    let done = generated.get(module)
    if (!done) generated.set(module, (done = generate(module, log)))
    return done
  }
  // the manifests of a whole sdk pass a gigabyte, so a caller walking it keeps none
  const read = async (
    module: string,
    log: (message: string) => void,
  ): Promise<Cached> => {
    await ensure(module, log)
    return JSON.parse(readFileSync(manifest(module), 'utf8'))
  }
  const tables = new Map<string, Promise<Cached>>()
  const table = (module: string, log: (message: string) => void) => {
    let cached = tables.get(module)
    if (!cached) tables.set(module, (cached = read(module, log)))
    return cached
  }
  // a cached table compiled nothing here, so what its compile learned comes with it
  const readyFor = async (cached: Cached) => {
    const result = await ready()
    for (const [from, to] of cached.imports) result.imports.set(from, to)
    return result
  }

  // a framework the tables only pass values of contributes its conformances,
  // less those the compiler rejected for its table
  const types = async (module: string, log: (message: string) => void) => {
    if (existsSync(typesFile(module))) return
    const cached = await table(module, log)
    const { bridge, symbols, imports } = await readyFor(cached)
    const exclude = new Map(cached.exclusions)
    const emitTypes = () =>
      withImports(
        emitModule(loadGraph(module, platform)!, bridge, symbols, exclude, {
          conformancesOnly: true,
          table: tableName(module),
        }).swift,
        imports,
      )
    // validate a temp file and publish atomically, so a failure or kill never
    // leaves an unvalidated file for the existsSync fast path to serve
    const tmp = `${typesFile(module)}.${process.pid}.tmp.swift`
    try {
      writeFileSync(tmp, emitTypes())
      // a cached table teaches nothing, so the conformances learn their own
      // implementation-detail imports rather than trusting earlier tables
      for (;;) {
        const errors = await typecheck([tmp], [], platform)
        if (!learnImplementationDetails(errors, imports)) {
          if (errors.length)
            throw new Error(
              `[one] ${module} conformances do not compile:\n${errors.join('\n').replaceAll(tmp, typesFile(module))}`,
            )
          renameSync(tmp, typesFile(module))
          return
        }
        writeFileSync(tmp, emitTypes())
      }
    } finally {
      rmSync(tmp, { force: true })
    }
  }
  async function selectedTable(
    module: string,
    ids: ReadonlySet<number>,
    protocols: ReadonlySet<string>,
    log: (message: string) => void,
  ) {
    const cached = await table(module, log)
    const entries = cached.entries.filter(({ id }) => ids.has(id))
    const ordered = entries.map(({ id }) => id).sort((a, b) => a - b)
    // wasi retries reconstruct the emitted swift before mapping diagnostics.
    const key = createHash('sha256')
      .update(JSON.stringify([ordered, [...protocols].sort()]))
      .update(sdkTableRevision())
      .update(JSON.stringify(cached))
      .digest('hex')
    const file = join(cache, `OneSDK_${module}.${key}.swift`)
    const metadataPath = (revision: string) => {
      const metaKey = createHash('sha256').update(revision).digest('hex')
      return join(cache, `OneSDK_${module}.${key}.${metaKey}.json`)
    }
    const message = `[one] ${module} bindings: ${entries.length}/${cached.entries.length} bundled entries`
    if (existsSync(file)) {
      const saved = readSdkCacheRecord(
        metadataPath((graphRevision ??= graphCacheRevision())),
      )
      if (
        Array.isArray(saved) &&
        saved.every((item): item is string => typeof item === 'string')
      ) {
        log(message)
        return { file, modules: saved }
      }
    }
    const {
      bridge,
      symbols,
      imports,
      graphRevision: preparedRevision,
    } = await readyFor(cached)
    const cold = new Set(cached.entries.flatMap(({ requires }) => requires ?? []))
    const dependencies = new Set(
      entries.flatMap((entry) =>
        entryUsrs(entry).map((usr) => bridge.index.get(usr)?.module ?? ''),
      ),
    )
    dependencies.delete('')
    dependencies.delete(module)
    for (const dependency of cold) dependencies.delete(dependency)
    if (!existsSync(file)) {
      const graph = loadGraph(module, platform)
      if (!graph) throw new Error(`[one] no symbol graph for ${module}`)
      const output = emitModule(graph, bridge, symbols, new Map(cached.exclusions), {
        table: tableName(module),
        entryIds: new Set(ordered),
        protocolUsrs: protocols,
        warm: cold.size
          ? new Set([...known].filter((name) => !cold.has(name)))
          : undefined,
      })
      if (output.entries.length !== ordered.length)
        throw new Error(
          `[one] selected ${module} bindings differ from the compiled manifest`,
        )
      const temporary = `${file}.${process.pid}.tmp.swift`
      try {
        for (;;) {
          writeFileSync(temporary, withImports(output.swift, imports))
          const errors = await typecheck([temporary], output.gated, platform)
          if (learnImplementationDetails(errors, imports)) continue
          if (errors.length)
            throw new Error(
              `[one] selected ${module} bindings do not compile:\n${errors.join('\n')}`,
            )
          renameSync(temporary, file)
          break
        }
      } finally {
        rmSync(temporary, { force: true })
      }
    }
    const modules = [...dependencies].sort()
    if (preparedRevision) writeSdkCacheRecord(metadataPath(preparedRevision), modules)
    log(message)
    return { file, modules }
  }

  return {
    dir: cache,
    known,
    ready,
    ensure,
    read,
    table,
    types,
    selectedTable,
    tableFile,
    typesFile,
    facadeFile,
    tableName,
    generation,
  }
}

export async function readSdkFacade(module: string, platform: AppleSdkPlatform) {
  const cache = sdkCache(platform)
  await cache.ensure(module, console.info)
  return readFileSync(cache.facadeFile(module), 'utf8')
}

// generates (or reuses) the tables and conformances an app needs and returns
// the swift files to compile, keyed by file name
export async function generateAppSdk(
  frameworks: string[],
  log = console.info,
  selection?: SdkLinkSelection,
  platform: AppleSdkPlatform = 'ios',
) {
  const {
    known,
    ready,
    table,
    types,
    selectedTable,
    tableFile,
    typesFile,
    facadeFile,
    tableName,
    generation,
  } = sdkCache(platform)
  const files = new Map<string, string>()
  const facades = new Map<string, string>()
  const referenced = new Set<string>()
  for (const module of frameworks) {
    const ids = selection?.entries.get(module)
    const selected =
      selection && ids && (await selectedTable(module, ids, selection.protocols, log))
    const { modules } = selected ?? (await table(module, log))
    files.set(`OneSDK_${module}.swift`, selected?.file ?? tableFile(module))
    facades.set(`${module}.ts`, facadeFile(module))
    for (const m of modules) referenced.add(m)
  }
  for (const module of [...referenced].sort()) {
    if (frameworks.includes(module) || !known.has(module)) continue
    await types(module, log)
    files.set(`OneSDK_${module}.types.swift`, typesFile(module))
  }
  const swiftFlags = frameworks.flatMap((module) => ['-D', frameworkFlag(module)])
  // snapshot generated sources in memory so a concurrent cache prune during a long
  // WASI Swift build cannot ENOENT when reemitForWasi maps target diagnostics
  const initialSources = new Map(
    [...files].map(([name, file]) => [name, readFileSync(file, 'utf8')]),
  )
  const revisions = new Map<
    string,
    { source: string; excluded: Map<string, string>; unlinked: Set<string> }
  >()
  async function reemitForWasi(diagnostic: string) {
    const issues = new Map<string, { source: string[]; symbols: Set<string> }>()
    for (const line of diagnostic.split('\n')) {
      const source = /^(?:[^:]+\/)?(OneSDK_\w+(?:\.types)?\.swift):\d+:\d+: error:/.exec(
        line,
      )
      const link =
        /^wasm-ld: error: .+\/(OneSDK_\w+(?:\.types)?\.swift)\.o: undefined symbol: (?:(\w+)|\._OBJC_REF_CLASS_(\w+))$/.exec(
          line,
        )
      const name = source?.[1] ?? link?.[1]
      if (!name || !files.has(name)) continue
      const issue = issues.get(name) ?? { source: [], symbols: new Set<string>() }
      if (source) issue.source.push(line)
      if (link?.[3]) issue.symbols.add(`c:objc(cs)${link[3]}`)
      if (link?.[2]) {
        issue.symbols.add(`c:@${link[2]}`)
        issue.symbols.add(`c:@F@${link[2]}`)
      }
      issues.set(name, issue)
    }
    if (!issues.size) return
    const { bridge, symbols } = await ready()
    let changed = false
    for (const [name, issue] of issues) {
      const conformancesOnly = name.endsWith('.types.swift')
      const module = basename(name, conformancesOnly ? '.types.swift' : '.swift').slice(
        'OneSDK_'.length,
      )
      const graph = loadGraph(module, platform)
      if (!graph) continue
      const cached = await table(module, log)
      const ids = conformancesOnly ? undefined : selection?.entries.get(module)
      const cold = ids
        ? new Set(cached.entries.flatMap(({ requires }) => requires ?? []))
        : undefined
      // replay the import scope used for the original table
      let warm: ReadonlySet<string> | undefined
      if (cold?.size) warm = new Set([...known].filter((name) => !cold.has(name)))
      else if (!ids && !conformancesOnly && cached.warm) warm = new Set(cached.warm)

      const options: EmitOptions = {
        table: tableName(module),
        conformancesOnly,
        entryIds:
          ids &&
          new Set(cached.entries.filter(({ id }) => ids.has(id)).map(({ id }) => id)),
        protocolUsrs: ids && selection?.protocols,
        warm,
      }
      const file = files.get(name)!
      const previous = revisions.get(name)
      const excluded = new Map(previous?.excluded ?? cached.exclusions)
      const unlinked = new Set(previous?.unlinked)
      const baseline = emitModule(graph, bridge, symbols, excluded, {
        ...options,
        unlinked,
      })
      const source =
        previous?.source ?? initialSources.get(name) ?? readFileSync(file, 'utf8')
      const lines = source.split('\n')
      const imports = new Map<string, string>()
      for (const [index, line] of baseline.swift.split('\n').entries()) {
        const target = lines[index]
        if (
          target?.startsWith('import ') &&
          line.startsWith('import ') &&
          target !== line
        )
          imports.set(line.slice(7), target.slice(7))
      }
      if (withImports(baseline.swift, imports) !== source) continue
      const rejectedEntries = rejected(source, baseline, issue.source)
      let changedFile = false
      for (const [key, reason] of rejectedEntries) {
        if (excluded.has(key)) continue
        excluded.set(key, reason)
        changedFile = true
      }
      for (const symbol of issue.symbols) {
        if (
          unlinked.has(symbol) ||
          !graph.symbols.some(({ identifier }) => identifier.precise === symbol)
        )
          continue
        unlinked.add(symbol)
        const reason = `link: ${symbol.replace(/^c:(?:@(?:F@)?|objc\(cs\))/, '')}`
        for (const entry of baseline.entries)
          if (entry.usr === symbol || entryUsrs(entry).includes(symbol))
            excluded.set(entry.key, reason)
        changedFile = true
      }
      if (!changedFile) continue
      const output = emitModule(graph, bridge, symbols, excluded, {
        ...options,
        unlinked,
      })
      const emitted = withImports(output.swift, imports)
      if (emitted === source) continue
      revisions.set(name, { source: emitted, excluded, unlinked })
      log(
        `[one] ${module} WASI bindings: ${output.entries.length}/${baseline.entries.length} entries after target diagnostics`,
      )
      changed = true
    }
    if (changed)
      return new Map(
        [...files].map(([name, file]) => [
          name,
          revisions.get(name)?.source ??
            initialSources.get(name) ??
            readFileSync(file, 'utf8'),
        ]),
      )
  }
  return { files, facades, generation, swiftFlags, reemitForWasi }
}

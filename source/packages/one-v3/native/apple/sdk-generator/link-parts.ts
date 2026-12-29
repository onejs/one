// cuts a framework's finished table into the parts an app links one by one
import { existsSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { sdkCache, type Cached } from './app'
import { sdkGeneratorRevision, writeSdkCacheRecord } from './cache'
import { entryUsrs, moduleEmitter } from './emit'
import { emitProtocols } from './emit-protocols'
import { withImports } from './generate'
import { loadGraph } from './graph'
import { appleSdkTargets, type AppleSdkPlatform } from './target'

export type SdkNativeLinkPart = {
  name: string
  framework: string
  source?: string
} & (
  | { table: string; ids: number[]; requires: string[]; types: string[] }
  | { protocol: string; types: string[] }
  | { typesOnly: true }
)

// simd has no symbol graph. a table reaches its types through frameworks that re-export it
const SIMD_USR = /^(?:s:4simd|c:@\w+@(?:simd|matrix|vector)_)/

// a framework's parts, with what they were cut for
type FrameworkParts = {
  revision: string
  precompiled: boolean
  // frameworks its entries are gated on, and those this set of frameworks lacks
  requires: string[]
  missing: string[]
  // modules whose conformances its parts compile against
  support: string[]
  parts: SdkNativeLinkPart[]
}

type Cache = ReturnType<typeof sdkCache>
type Log = (message: string) => void

// every runtime slice of a platform links the same parts, so they are kept beside the
// tables. only this module writes the record, so its revision vouches for its shape
function readParts(file: string): FrameworkParts | undefined {
  if (!existsSync(file)) return
  const record: FrameworkParts = JSON.parse(readFileSync(file, 'utf8'))
  return record.revision === sdkGeneratorRevision() ? record : undefined
}

// `precompiled` frameworks keep one part per group. an installed build compiles the
// rest from source, so those split smaller
export async function generateAppSdkLinkParts({
  frameworks,
  precompiled,
  platform = 'ios',
  jobs = 1,
  log = console.info,
}: {
  frameworks: readonly string[]
  precompiled: ReadonlySet<string>
  platform?: AppleSdkPlatform
  jobs?: number
  log?: Log
}) {
  const cache = sdkCache(platform)
  // a missing table mostly waits on one compiler per sdk
  const queue = frameworks.values()
  const workers = Math.floor(jobs / appleSdkTargets[platform].sdks.length)
  await Promise.all(
    Array.from({ length: Math.min(Math.max(workers, 1), 4) }, async () => {
      for (const framework of queue) await cache.ensure(framework, log)
    }),
  )
  const available = new Set(frameworks)
  const parts: SdkNativeLinkPart[] = []
  // a set visits the modules a framework adds while this loop runs. one framework's
  // graph is alive at a time
  const support = new Set(frameworks)
  for (const framework of support) {
    const file = join(cache.dir, `OneSDK_${framework}.parts.json`)
    const base = precompiled.has(framework)
    const missing = (requires: string[]) =>
      available.has(framework) ? requires.filter((name) => !available.has(name)) : ['*']
    let record = readParts(file)
    if (
      record?.precompiled !== base ||
      record.missing.join() !== missing(record.requires).join()
    ) {
      const cached = await cache.read(framework, log)
      const requires = [
        ...new Set(cached.entries.flatMap(({ requires }) => requires ?? [])),
      ].sort()
      record = {
        revision: sdkGeneratorRevision(),
        precompiled: base,
        requires,
        missing: missing(requires),
        ...(await cutParts(cache, framework, cached, platform, {
          base,
          tables: available.has(framework),
          available,
        })),
      }
      writeSdkCacheRecord(file, record)
      log(`[one] ${framework}: ${record.parts.length} linkable SDK parts`)
    }
    for (const part of record.parts) parts.push(part)
    for (const module of record.support) support.add(module)
  }
  return parts
}

async function cutParts(
  cache: Cache,
  framework: string,
  cached: Cached,
  platform: AppleSdkPlatform,
  options: { base: boolean; tables: boolean; available: ReadonlySet<string> },
) {
  const { bridge, symbols } = await cache.ready()
  const graph = loadGraph(framework, platform)
  if (!graph) throw new Error('[one] missing linkable SDK graph for ' + framework)
  const imports = new Map(cached.imports)
  const exclude = new Map(cached.exclusions)
  const emit = moduleEmitter(graph, bridge, symbols, exclude)
  const parts: SdkNativeLinkPart[] = []
  const support = new Set<string>()
  if (options.tables) {
    const groups = new Map<
      string,
      { ids: number[]; types: string[]; requires: string[] }
    >()
    const cold = new Set(cached.entries.flatMap(({ requires }) => requires ?? []))
    for (const entry of cached.entries) {
      const requires = (entry.requires ?? []).toSorted()
      const types = [
        ...new Set(
          entryUsrs(entry).flatMap((usr) => bridge.index.get(usr)?.module ?? []),
        ),
      ]
        .filter(
          (module) =>
            module !== framework && cache.known.has(module) && !cold.has(module),
        )
        .sort()
      const key = JSON.stringify([types, requires])
      const group = groups.get(key)
      if (group) group.ids.push(entry.id)
      else groups.set(key, { ids: [entry.id], types, requires })
    }
    const size = Math.max(64, Math.ceil(cached.entries.length / 16))
    const tables = [...groups.values()].flatMap((group) => {
      if (options.base) return [group]
      const chunks = []
      for (let at = 0; at < group.ids.length; at += size)
        chunks.push({ ...group, ids: group.ids.slice(at, at + size) })
      return chunks
    })
    const warm = new Set([...cache.known].filter((name) => !cold.has(name)))
    const entries = new Map(cached.entries.map((entry) => [entry.id, entry]))
    const imported = new Set(
      readFileSync(join(cache.dir, `OneSDK_${framework}.swift`), 'utf8')
        .split('\n')
        .flatMap((line) => /^import (\S+)$/.exec(line)?.[1] ?? []),
    )
    const qualifiers = [...imported]
      .filter((module) => !cold.has(module))
      .map((module) => [module, new RegExp(`\\b${module}\\.`)] as const)
    // the emitter keeps an import for the types it registered, and in a whole table one
    // entry's import covers another's. a part gets back those its own entries spell. a type's
    // spelling can name a public parent of its module, SwiftUI for SwiftUICore's AnyView.
    // a whole table can also reach a module through a framework it imports, as EventKit's
    // reaches AppKit through MapKit, so a prebuilt part imports that module by name. a source
    // part does not, because it can reach SwiftUICore, which swift refuses to import
    const importing = (swift: string, ids: number[]) => {
      const modules = new Set(
        qualifiers.flatMap(([module, spelled]) => (spelled.test(swift) ? module : [])),
      )
      for (const usr of new Set(ids.flatMap((id) => entryUsrs(entries.get(id)!)))) {
        const info = bridge.index.get(usr)
        if (!info) {
          if (SIMD_USR.test(usr)) modules.add('simd')
          continue
        }
        const module = imports.get(info.module) ?? info.module
        if (
          (imported.has(module) || (options.base && cache.known.has(info.module))) &&
          !cold.has(info.module) &&
          new RegExp(`\\b${info.path[0]}\\b`).test(swift)
        )
          modules.add(module)
      }
      const lines = [...modules]
        .sort()
        .map((module) => `import ${module}\n`)
        .filter((line) => !swift.includes('\n' + line))
      return swift.replace(/^import One\n/m, (line) => line + lines.join(''))
    }
    for (const [index, group] of tables.entries()) {
      const nativeName = `${framework}_Part${index}`
      const table = `${cache.tableName(framework)}_Part${index}`
      const name = `OneSDK_${nativeName}.swift`
      if (group.requires.some((module) => !options.available.has(module))) {
        parts.push({ ...group, framework, table, name })
        continue
      }
      const output = emit({
        table,
        nativeName,
        omitConformances: true,
        entryIds: new Set(group.ids),
        protocolUsrs: new Set(),
        warm,
      })
      if (output.entries.length !== group.ids.length)
        throw new Error(
          '[one] linkable SDK entries differ from the manifest for ' + framework,
        )
      parts.push({
        ...group,
        framework,
        table,
        name,
        source: importing(withImports(output.swift, imports), group.ids),
      })
      for (const module of group.types) support.add(module)
    }
  }
  const conformances = emit({
    table: `${cache.tableName(framework)}_Types`,
    nativeName: `${framework}_Types`,
    conformancesOnly: true,
    entryIds: new Set(),
    protocolUsrs: new Set(),
  })
  parts.push({
    framework,
    typesOnly: true,
    name: `OneSDK_${framework}_Types.swift`,
    source: withImports(conformances.swift, imports),
  })
  const factories = new Map<string, { source: string; modules: string[] }>()
  emitProtocols(graph, bridge, symbols, exclude, [], undefined, factories)
  for (const [index, [protocol, { source, modules }]] of [...factories].entries()) {
    const header = [...new Set(['Foundation', 'One', framework, ...modules])]
      .map((module) => `import ${module}`)
      .join('\n')
    const types = modules
      .filter((name) => name !== framework && cache.known.has(name))
      .sort()
    for (const name of types) support.add(name)
    parts.push({
      framework,
      protocol,
      types,
      name: `OneSDK_${framework}_Factory${index}.swift`,
      source: withImports(header + '\n\n' + source + '\n', imports),
    })
  }
  return { support: [...support], parts }
}

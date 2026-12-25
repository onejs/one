// reads the public api of every Apple SDK module from apple's symbol graphs. the
// graphs carry objective-c frameworks as swift sees them and swift-only
// frameworks alike, so one reader covers the whole sdk.
import { execFile, execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { promisify } from 'node:util'
import { appleSdkTargets, type AppleSdkPlatform } from './target'

const run = promisify(execFile)

export type Fragment = { kind: string; spelling: string; preciseIdentifier?: string }

type Constraint = {
  kind: 'conformance' | 'sameType' | 'superclass'
  lhs: string
  rhs: string
  rhsPrecise?: string
}

export type Symbol = {
  kind: { identifier: string }
  identifier: { precise: string }
  pathComponents: string[]
  names: { title: string }
  accessLevel: string
  declarationFragments?: Fragment[]
  functionSignature?: {
    parameters?: {
      name: string
      internalName?: string
      declarationFragments: Fragment[]
    }[]
    returns?: Fragment[]
  }
  availability?: {
    domain: string
    introduced?: { major: number; minor?: number }
    deprecated?: { major: number; minor?: number }
    obsoleted?: { major: number }
    isUnconditionallyUnavailable?: boolean
    isUnconditionallyDeprecated?: boolean
  }[]
  swiftGenerics?: { parameters?: { name: string }[]; constraints?: Constraint[] }
  swiftExtension?: { extendedModule: string; constraints?: Constraint[] }
  location?: { uri: string }
  // set by addInheritedInitializers for init() the graph omits; the checker
  // uses it to tell synthesized initializers from declared legal ones
  synthesizedInit?: true
}

export type Relationship = {
  kind: string
  source: string
  target: string
  targetFallback?: string
}

export type Graph = {
  module: string
  platform: AppleSdkPlatform
  symbols: Symbol[]
  relationships: Relationship[]
}

function requireDarwinXcrun() {
  if (process.platform !== 'darwin') {
    throw new Error(
      `One Apple SDK binding generation requires macOS with Xcode (xcrun is unavailable on ${process.platform}).`,
    )
  }
}

export const sdkPath = (sdk = 'iphonesimulator') => {
  requireDarwinXcrun()
  // runner-toolchain-platform: darwin
  return execFileSync('xcrun', ['--sdk', sdk, '--show-sdk-path'], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
}

const sdkVersions = new Map<AppleSdkPlatform, string>()
export function sdkVersion(platform: AppleSdkPlatform = 'ios') {
  let version = sdkVersions.get(platform)
  if (!version) {
    requireDarwinXcrun()
    // runner-toolchain-platform: darwin
    version = execFileSync(
      'xcrun',
      ['--sdk', appleSdkTargets[platform].sdks[0].sdk, '--show-sdk-version'],
      { encoding: 'utf8', windowsHide: true },
    ).trim()
    sdkVersions.set(platform, version)
  }
  return version
}

// every public module an app can import: each framework that ships a module,
// the cross-import overlays (`_MapKit_SwiftUI` holds what MapKit adds to
// SwiftUI) and modules that declare types a framework re-exports
// (`_LocationEssentials` declares CLLocation for CoreLocation), plus the
// swift-only system libraries. the standard library and the c library stay out.
const SWIFT_LIBRARIES = [
  'Dispatch',
  'Distributed',
  'ObjectiveC',
  'Observation',
  'RegexBuilder',
  'Spatial',
  'Synchronization',
  'System',
]

export function sdkModules(sdk = sdkPath()): string[] {
  const dir = join(sdk, 'System/Library/Frameworks')
  const frameworks = readdirSync(dir)
    .filter((entry) => entry.endsWith('.framework'))
    .map((entry) => entry.slice(0, -'.framework'.length))
    .filter((module) => existsSync(join(dir, `${module}.framework/Modules`)))
  const libraries = SWIFT_LIBRARIES.filter((module) =>
    existsSync(join(sdk, `usr/lib/swift/${module}.swiftmodule`)),
  )
  return [...frameworks, ...libraries].sort()
}

export function sdkModuleImports(module: string, platform: AppleSdkPlatform): string[] {
  // iokit does not re-export the power sources module from its umbrella.
  return platform === 'macos' && module === 'IOKit' ? [module, 'IOKit.ps'] : [module]
}

// graphs depend only on the sdk, so every checkout shares one cache
function cacheDir(version: string, sdk = 'iphonesimulator') {
  const dir = join(
    homedir(),
    '.cache',
    'one',
    'sdk-graphs',
    sdk === 'iphonesimulator' ? version : `${version}-${sdk}`,
  )
  mkdirSync(dir, { recursive: true })
  return dir
}

export function graphCacheDirs(platform: AppleSdkPlatform = 'ios') {
  const version = sdkVersion(platform)
  return {
    version,
    root: join(homedir(), '.cache', 'one', 'sdk-graphs'),
    directories: appleSdkTargets[platform].sdks.map(({ sdk }) => cacheDir(version, sdk)),
  }
}

export function graphCacheRevision({ directories } = graphCacheDirs()) {
  const hash = createHash('sha256')
  for (const dir of directories) {
    hash.update(dir).update('\0')
    for (const name of readdirSync(dir)
      .filter((name) => name.endsWith('.symbols.json'))
      .sort()) {
      const stat = statSync(join(dir, name), { bigint: true })
      hash.update(
        `${name}:${stat.dev}:${stat.ino}:${stat.size}:${stat.mtimeNs}:${stat.ctimeNs}\n`,
      )
    }
  }
  return hash.digest('hex')
}

async function extractGraph(module: string, sdk: string, target: string, dir: string) {
  const work = mkdtempSync(join(dir, '.work-'))
  try {
    await run(
      'xcrun',
      [
        'swift-symbolgraph-extract',
        '-module-name',
        module,
        '-target',
        target,
        '-sdk',
        sdk,
        '-output-dir',
        work,
        '-minimum-access-level',
        'public',
      ],
      { maxBuffer: 64 * 1024 * 1024 },
    )
    for (const file of readdirSync(work)) renameSync(join(work, file), join(dir, file))
  } finally {
    rmSync(work, { recursive: true, force: true })
  }
}

// the control recipes use the declared iOS 17 simulator graph in its original order.
export async function readControlModuleGraph(
  module: string,
): Promise<Pick<Graph, 'symbols' | 'relationships'>> {
  const { sdk, triple } = appleSdkTargets.ios.sdks[0]
  const dir = cacheDir(`${sdkVersion()}-${triple}`)
  const file = join(dir, `${module}.symbols.json`)
  if (!existsSync(file)) await extractGraph(module, sdkPath(sdk), triple, dir)
  const graph: Pick<Graph, 'symbols' | 'relationships'> = {
    symbols: [],
    relationships: [],
  }
  readGraphFile(
    file,
    (symbol) => graph.symbols.push(symbol),
    (relationship) => graph.relationships.push(relationship),
  )
  return graph
}

// extracts the graphs the cache lacks, a few at a time. a module the extractor
// cannot load is reported with its error, never dropped.
export async function extractGraphs(
  modules: string[],
  {
    concurrency = 6,
    platform = 'ios',
  }: { concurrency?: number; platform?: AppleSdkPlatform } = {},
): Promise<{ extracted: string[]; failed: { module: string; error: string }[] }> {
  const version = sdkVersion(platform)
  const targets = appleSdkTargets[platform].sdks.map(({ sdk, extractionTriple }) => ({
    dir: cacheDir(version, sdk),
    sdk: sdkPath(sdk),
    target: extractionTriple,
    cached: new Set<string>(),
  }))
  for (const t of targets) {
    for (const file of readdirSync(t.dir)) {
      const name = /^(.*?)(?:@[^@]+)?\.symbols\.json$/.exec(file)?.[1]
      if (name) t.cached.add(name)
    }
  }
  const pending = modules
    .flatMap((module) => sdkModuleImports(module, platform))
    .filter((module) => targets.some((t) => !t.cached.has(module)))
  const failed: { module: string; error: string }[] = []
  const extracted: string[] = []
  let next = 0
  const worker = async () => {
    while (next < pending.length) {
      const module = pending[next++]
      try {
        for (const t of targets) {
          if (t.cached.has(module)) continue
          await extractGraph(module, t.sdk, t.target, t.dir)
        }
        extracted.push(module)
      } catch (error) {
        const text =
          error instanceof Error && 'stderr' in error
            ? String(error.stderr)
            : String(error)
        failed.push({
          module,
          error:
            text.split('\n').find((line) => line.includes('error')) ?? text.slice(0, 200),
        })
      }
    }
  }
  await Promise.all(Array.from({ length: concurrency }, worker))
  return { extracted, failed }
}

// a module's own graph plus the extension graphs it declares on other modules
// (`HealthKit@Foundation.symbols.json`), which hold members it adds to them. a
// cross-import overlay has only extension graphs. symbols missing from the
// device sdk (such as Foundation's simulator-only SocketPort) are dropped.
export function loadGraph(
  module: string,
  platform: AppleSdkPlatform = 'ios',
): Graph | null {
  const {
    directories: [dir, deviceDir],
  } = graphCacheDirs(platform)
  const imports = sdkModuleImports(module, platform)
  const files = readdirSync(dir).filter(
    (file) =>
      imports.some(
        (name) => file === `${name}.symbols.json` || file.startsWith(`${name}@`),
      ) && file.endsWith('.symbols.json'),
  )
  if (!files.length) return null
  const dropped = new Set<string>()
  const graph: Graph = { module, platform, symbols: [], relationships: [] }
  for (const file of files) {
    const deviceFile = deviceDir && join(deviceDir, file)
    const deviceIds = new Set<string>()
    if (deviceFile && existsSync(deviceFile))
      readGraphFile(deviceFile, (symbol) => deviceIds.add(symbol.identifier.precise))
    readGraphFile(
      join(dir, file),
      (symbol) => {
        if (deviceIds.size && !deviceIds.has(symbol.identifier.precise)) {
          dropped.add(symbol.identifier.precise)
        } else {
          graph.symbols.push(symbol)
        }
      },
      (relationship) => graph.relationships.push(relationship),
    )
  }
  if (dropped.size) {
    graph.relationships = graph.relationships.filter(
      (r) => !dropped.has(r.source) && !dropped.has(r.target),
    )
  }
  addInheritedInitializers(graph)
  return graph
}

// symbol graphs can exceed hundreds of megabytes. parse one array member at a
// time so the device graph never expands into an entire second object tree.
function readGraphFile(
  file: string,
  symbol: (value: Symbol) => void,
  relationship?: (value: Relationship) => void,
) {
  const json = readFileSync(file, 'utf8')
  const tokens = /[{}\[\]"\\]/g
  let depth = 0
  let quoted = false
  let seenSymbols = false
  let token: RegExpExecArray | null
  while ((token = tokens.exec(json))) {
    const char = token[0]
    if (quoted) {
      if (char === '\\') tokens.lastIndex++
      else if (char === '"') quoted = false
    } else if (char === '"') {
      const array =
        depth === 1 && /^"(symbols|relationships)"\s*:\s*\[/.exec(json.slice(token.index))
      if (!array) {
        quoted = true
        continue
      }
      if (array[1] === 'symbols') seenSymbols = true
      let at = token.index + array[0].length
      for (;;) {
        while (/\s/.test(json[at] ?? '')) at++
        if (json[at] === ']') break
        if (json[at] !== '{')
          throw new SyntaxError(`Invalid symbol graph array in ${file}`)
        const start = at
        tokens.lastIndex = at
        let objectDepth = 0
        let inString = false
        while ((token = tokens.exec(json))) {
          if (inString) {
            if (token[0] === '\\') tokens.lastIndex++
            else if (token[0] === '"') inString = false
          } else if (token[0] === '"') inString = true
          else if (token[0] === '{') objectDepth++
          else if (token[0] === '}' && --objectDepth === 0) break
        }
        if (!token) throw new SyntaxError(`Unterminated symbol graph array in ${file}`)
        if (array[1] === 'symbols')
          symbol(JSON.parse(json.slice(start, tokens.lastIndex)))
        else if (relationship)
          relationship(JSON.parse(json.slice(start, tokens.lastIndex)))
        at = tokens.lastIndex
        while (/\s/.test(json[at] ?? '')) at++
        if (json[at] === ']') break
        if (json[at++] !== ',')
          throw new SyntaxError(`Invalid symbol graph array in ${file}`)
      }
      tokens.lastIndex = at + 1
    } else if (char === '{' || char === '[') depth++
    else if (char === '}' || char === ']') depth--
  }
  if (
    depth !== 0 ||
    quoted ||
    !seenSymbols ||
    !/^\s*\{/.test(json) ||
    !/\}\s*$/.test(json)
  ) {
    throw new SyntaxError(`Incomplete symbol graph in ${file}`)
  }
}

// an objective-c class inherits -init from NSObject, but a symbol graph lists
// only the initializers a class declares, and lists none it marks unavailable.
// each subclass that declares no init() gets one, marked synthesized so the
// inherited-init checker can probe it; the compilers reject it where the class
// makes init unavailable, and generation drops it with that reason.
function addInheritedInitializers(graph: Graph) {
  const subclasses = new Set(
    graph.relationships.filter((r) => r.kind === 'inheritsFrom').map((r) => r.source),
  )
  const declared = new Set(
    graph.symbols
      .filter(
        (s) => s.kind.identifier === 'swift.init' && s.pathComponents.at(-1) === 'init()',
      )
      .map((s) => s.pathComponents.slice(0, -1).join('.')),
  )
  for (const owner of graph.symbols.filter((s) => s.kind.identifier === 'swift.class')) {
    const usr = owner.identifier.precise
    if (
      !usr.startsWith('c:objc(cs)') ||
      !subclasses.has(usr) ||
      declared.has(owner.pathComponents.join('.'))
    )
      continue
    const init = `${usr}(im)init`
    graph.symbols.push({
      kind: { identifier: 'swift.init' },
      identifier: { precise: init },
      pathComponents: [...owner.pathComponents, 'init()'],
      names: { title: 'init()' },
      accessLevel: owner.accessLevel,
      declarationFragments: [
        { kind: 'keyword', spelling: 'init' },
        { kind: 'text', spelling: '()' },
      ],
      functionSignature: { parameters: [] },
      synthesizedInit: true,
    })
    graph.relationships.push({ kind: 'memberOf', source: init, target: usr })
  }
}

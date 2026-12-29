import { execFile, execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { promisify } from 'node:util'
import { Bridge, buildIndex, collectFacts, type DeclarationInfo } from './bridge'
import { cLinkageSwiftFlags, writeCLinkageModules } from './c-linkage'
import {
  readSdkCacheRecord,
  rememberSdkCheck,
  sdkTableRevision,
  writeSdkCacheRecord,
} from './cache'
import { emitModule, type ModuleOutput } from './emit'
import {
  graphCacheDirs,
  graphCacheRevision,
  loadGraph,
  sdkModuleImports,
  sdkModules,
  sdkPath,
  type Symbol,
} from './graph'
import { checkInheritedInits } from './inherited-inits'
import {
  appleSdkTargets,
  frameworkFlag,
  type AppleSdk,
  type AppleSdkPlatform,
} from './target'

const run = promisify(execFile)
export const RUNTIME = resolve(import.meta.dirname, '../ios/SDK/OneSDKRuntime.swift')

// One's module carries nitro's c++ headers, so a pod importing it compiles
// with c++ interop, and the typecheck must too
export const CXX_INTEROP = ['-cxx-interoperability-mode=default', '-Xcc', '-std=c++20']
// xcode builds clang modules explicitly, and with c++ interop that drops some
// imports implicit modules keep (UIEvent.ButtonMask.button), so the typecheck
// builds them the same way
const targetArgs = new Map<AppleSdk, { sdkRoot: string; args: string[] }>()
const target = (sdk: AppleSdk) => {
  let configuration = targetArgs.get(sdk)
  if (!configuration) {
    const path = sdkPath(sdk.sdk)
    configuration = {
      sdkRoot: path,
      args: [
        '-swift-version',
        '5',
        '-sdk',
        path,
        '-target',
        sdk.triple,
        '-explicit-module-build',
        ...CXX_INTEROP,
      ],
    }
    targetArgs.set(sdk, configuration)
  }
  return configuration
}

// the bindings compile in their own pod against One, so they typecheck against
// the runtime built as a module named One and see only what it makes public
const runtimeModules = new Map<AppleSdk, Promise<string>>()
function oneModule(sdk: AppleSdk) {
  let module = runtimeModules.get(sdk)
  if (!module) {
    module = (async () => {
      const dir = mkdtempSync(join(tmpdir(), 'one-sdk-runtime-'))
      process.once('exit', () => rmSync(dir, { recursive: true, force: true }))
      const moduleMap = writeCLinkageModules(join(dir, 'CLinkage'), target(sdk).sdkRoot)
      await run('xcrun', [
        'swiftc',
        '-emit-module',
        '-parse-as-library',
        '-module-name',
        'One',
        ...target(sdk).args,
        ...cLinkageSwiftFlags(moduleMap, target(sdk).sdkRoot),
        '-emit-module-path',
        join(dir, 'One.swiftmodule'),
        RUNTIME,
      ])
      return dir
    })()
    runtimeModules.set(sdk, module)
  }
  return module
}

// the exact compiler and sdk an answer holds for
const toolchains = new Map<AppleSdk, string>()
function toolchain(sdk: AppleSdk) {
  let identity = toolchains.get(sdk)
  if (!identity) {
    const xcrun = (...args: string[]) =>
      // runner-toolchain-platform: darwin
      execFileSync('xcrun', args, {
        encoding: 'utf8',
        stdio: ['ignore', 'pipe', 'ignore'],
        windowsHide: true,
      })
    identity =
      xcrun('swiftc', '--version') + xcrun('--sdk', sdk.sdk, '--show-sdk-build-version')
    toolchains.set(sdk, identity)
  }
  return identity
}

// silgen and the mandatory passes reject what the typecheck admits, such as a
// capturing closure passed as a c function pointer, so the check emits sil.
// the device and simulator sdks each declare api the other lacks
// (NSSocketPort is simulator only), so the bindings must compile for both
export async function typecheck(
  files: string[],
  frameworks: string[] = [],
  platform: AppleSdkPlatform = 'ios',
) {
  const sources = files.map((file) => readFileSync(file, 'utf8'))
  // the module maps and runtime every check compiles against
  const linkage = join(import.meta.dirname, 'c-linkage.ts')
  const against = [
    existsSync(linkage) ? readFileSync(linkage, 'utf8') : sdkTableRevision(),
    readFileSync(RUNTIME, 'utf8'),
  ]
  // an answer names files by position, since each run compiles in its own directory
  const names = files.map((_, index) => `<source ${index}>`)
  const renamed = (line: string, from: string[], to: string[]) =>
    from.reduce((text, name, index) => text.replaceAll(name, to[index]!), line)
  const errors = await Promise.all(
    appleSdkTargets[platform].sdks.map(async (sdk) => {
      const flags = [
        '-emit-sil',
        // only errors prune bindings. formatting the discarded warnings dominates UIKit.
        '-suppress-warnings',
        ...target(sdk).args,
        ...frameworks.flatMap((framework) => ['-D', frameworkFlag(framework)]),
      ]
      const answer = await rememberSdkCheck(
        ['typecheck', toolchain(sdk), flags, against, sources],
        async () =>
          (await compileErrors(sdk, flags, files)).map((line) =>
            renamed(line, files, names),
          ),
      )
      return answer.map((line) => renamed(line, names, files))
    }),
  )
  return errors.flat()
}

async function compileErrors(sdk: AppleSdk, flags: string[], files: string[]) {
  try {
    const dir = await oneModule(sdk)
    await run(
      'xcrun',
      [
        'swiftc',
        ...flags,
        '-o',
        '/dev/null',
        ...cLinkageSwiftFlags(
          join(dir, 'CLinkage/module.modulemap'),
          target(sdk).sdkRoot,
        ),
        '-I',
        dir,
        ...files,
      ],
      { maxBuffer: 256 * 1024 * 1024 },
    )
    return []
  } catch (error) {
    const stderr =
      error instanceof Error && 'stderr' in error ? String(error.stderr) : String(error)
    const diagnostics = stderr
      .split('\n')
      .filter((line) => /^.*:\d+:\d+: error: /.test(line))
    if (!diagnostics.length) {
      const status =
        error instanceof Error && 'signal' in error && error.signal
          ? `signal ${error.signal}`
          : error instanceof Error && 'code' in error
            ? `exit ${error.code}`
            : 'unknown status'
      throw new Error(`[one] ${sdk.sdk} Swift compiler failed (${status}):\n${stderr}`, {
        cause: error,
      })
    }
    return diagnostics
  }
}

function readPreparedCache(file: string) {
  const record = readSdkCacheRecord(file)
  const validEntries = (entries: unknown) =>
    Array.isArray(entries) &&
    entries.every(
      (entry) =>
        Array.isArray(entry) &&
        entry.length === 2 &&
        typeof entry[0] === 'string' &&
        entry[1] &&
        typeof entry[1] === 'object',
    )
  if (
    !record ||
    typeof record !== 'object' ||
    !('index' in record) ||
    !('symbols' in record) ||
    !Array.isArray(record.index) ||
    !validEntries(record.index) ||
    !Array.isArray(record.symbols) ||
    !validEntries(record.symbols)
  )
    return null
  return {
    index: new Map<string, DeclarationInfo>(record.index),
    symbols: new Map<string, Symbol>(record.symbols),
  }
}

export function prepare(platform: AppleSdkPlatform = 'ios') {
  const modules = sdkModules(sdkPath(appleSdkTargets[platform].sdks[0].sdk))
  const locations = graphCacheDirs(platform)
  const graphRevision = graphCacheRevision(locations)
  const cacheKey = createHash('sha256')
    .update(JSON.stringify([sdkTableRevision(), graphRevision, modules]))
    .digest('hex')
  const dir = join(locations.root, 'prepared')
  const cacheFile = join(dir, `${locations.version}-${cacheKey}.json`)
  const cached = readPreparedCache(cacheFile)
  if (cached) {
    return {
      bridge: new Bridge(cached.index),
      symbols: cached.symbols,
      imports: new Map<string, string>(),
      graphRevision,
    }
  }
  const symbols = new Map<string, Symbol>()
  const facts = []
  for (const module of modules) {
    const graph = loadGraph(module, platform)
    if (!graph) continue
    facts.push(collectFacts(graph))
    // type declarations from every module, so isolation and owners resolve across frameworks
    for (const s of graph.symbols) {
      if (
        s.kind.identifier === 'swift.class' ||
        s.kind.identifier === 'swift.protocol' ||
        s.kind.identifier === 'swift.struct' ||
        s.kind.identifier === 'swift.enum'
      )
        symbols.set(s.identifier.precise, s)
    }
  }
  const index = buildIndex(facts)
  const stable = graphCacheRevision(locations) === graphRevision
  if (stable) {
    mkdirSync(dir, { recursive: true })
    writeSdkCacheRecord(cacheFile, { index: [...index], symbols: [...symbols] })
  }
  // modules the compiler says to import through their public parent, learned as generation runs
  const imports = new Map<string, string>()
  return {
    bridge: new Bridge(index),
    symbols,
    imports,
    graphRevision: stable ? graphRevision : undefined,
  }
}

export const IMPLEMENTATION_DETAIL =
  /module '([^']+)' is an implementation detail of '[^']+'; import '([^']+)' instead/

// swaps imports of implementation detail modules for their public parent,
// keeping line numbers so compiler errors still map to entries
export function withImports(swift: string, imports: Map<string, string>) {
  return swift.replace(/^import (\S+)$/gm, (line, module) =>
    imports.has(module) ? `import ${imports.get(module)}` : line,
  )
}

// records implementation-detail mappings the compiler reports, so later files
// import the public parent. returns whether anything new was learned.
export function learnImplementationDetails(
  errors: string[],
  imports: Map<string, string>,
) {
  let learned = false
  for (const error of errors) {
    const match = IMPLEMENTATION_DETAIL.exec(error)
    if (match && !imports.has(match[1])) {
      imports.set(match[1], match[2])
      learned = true
    }
  }
  return learned
}

// maps compiler errors in a generated file to the entries and conformances
// that caused them
export function rejected(swift: string, output: ModuleOutput, errors: string[]) {
  const lines = swift.split('\n')
  const out = new Map<string, string>()
  for (const error of errors) {
    const match = /:(\d+):\d+: error: (.*)$/.exec(error)
    if (!match) continue
    const line = Number(match[1]) - 1
    if (line < 0 || line >= lines.length) continue
    const reason = `compile: ${match[2]}`
    let implementation: string | undefined
    for (let at = line; at >= 0; at--) {
      if (lines[at] === '// end implementation' || lines[at].startsWith('enum OneSDK_'))
        break
      const marker = /^\/\/ implementation (.+)$/.exec(lines[at])
      if (marker) {
        implementation = marker[1]
        break
      }
    }
    if (implementation) {
      if (!out.has(implementation)) out.set(implementation, reason)
      continue
    }
    // a body bound inside its generic owner's extension falls back to the
    // canonical witness, as does the whole owner when the extension fails
    let opening: string | undefined
    for (
      let at = line;
      at >= 0 &&
      !lines[at].startsWith('@objc(') &&
      !lines[at].startsWith('// conformance ');
      at--
    ) {
      const marker = /^\/\/ open (.+)$/.exec(lines[at])
      if (marker) {
        opening = marker[1]
        break
      }
    }
    const entryCase = /^\s+case (\d+): /.exec(lines[line] ?? '')
    if (entryCase) {
      const entry = output.entries.find((e) => e.id === Number(entryCase[1]))
      // a caller-named generic falls back to the canonical witness
      const key =
        entry &&
        (opening
          ? `open:${entry.key}`
          : lines[line].includes('func oneSDKPick<')
            ? `pick:${entry.key}`
            : entry.key)
      if (key && !out.has(key)) out.set(key, reason)
      continue
    }
    if (opening) {
      if (!out.has(`open:${opening}`)) out.set(`open:${opening}`, reason)
      continue
    }
    for (let at = line; at >= 0 && !lines[at].startsWith('enum OneSDK_'); at--) {
      const conformance = /^\/\/ conformance (.+)$/.exec(lines[at])
      if (conformance) {
        if (!out.has(conformance[1])) out.set(conformance[1], reason)
        break
      }
    }
  }
  return out
}

// every module importing the framework brings into scope
async function importClosure(modules: string[], sdk: AppleSdk) {
  return new Set(
    await rememberSdkCheck(
      ['imports', toolchain(sdk), target(sdk).sdkRoot, sdk.triple, modules],
      () => scanImports(modules, sdk),
    ),
  )
}

async function scanImports(modules: string[], sdk: AppleSdk) {
  const dir = mkdtempSync(join(tmpdir(), 'one-sdk-imports-'))
  try {
    const source = join(dir, 'imports.swift')
    writeFileSync(source, modules.map((module) => `import ${module}\n`).join(''))
    const { stdout } = await run(
      'xcrun',
      [
        'swiftc',
        '-scan-dependencies',
        '-sdk',
        target(sdk).sdkRoot,
        '-target',
        sdk.triple,
        source,
      ],
      { maxBuffer: 256 * 1024 * 1024 },
    )
    const scan: { modules: Record<string, unknown>[] } = JSON.parse(stdout)
    return scan.modules.flatMap((item) =>
      Object.values(item).filter((name): name is string => typeof name === 'string'),
    )
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
}

// emits a framework, then drops what the compiler rejects until it compiles
export async function generateModule(
  module: string,
  prepared: ReturnType<typeof prepare>,
  out: string,
  { table, platform = 'ios' }: { table?: string; platform?: AppleSdkPlatform } = {},
  passes = 3,
) {
  const graph = loadGraph(module, platform)
  if (!graph) return null
  const imports = new Map(prepared.imports)
  const exclude = new Map<string, string>()
  for (const [usr, reason] of checkInheritedInits(module, graph)) exclude.set(usr, reason)
  if (platform === 'macos' && module === 'IOKit') {
    // the SDK declares these in headers but the dylib has no exports for them.
    exclude.set('c:@F@IORPCMessageFromMach', 'not exported by IOKit')
    exclude.set('c:@F@IOURLWriteDataAndPropertiesToResource', 'not exported by IOKit')
  }
  const file = join(out, `OneSDK_${module}.swift`)
  const generate = async (warm?: ReadonlySet<string>) => {
    for (let pass = 0; ; pass++) {
      const output = emitModule(graph, prepared.bridge, prepared.symbols, exclude, {
        table,
        warm,
      })
      output.swift = withImports(output.swift, imports)
      writeFileSync(file, output.swift)
      const errors = await typecheck([file], output.gated, platform)
      if (learnImplementationDetails(errors, imports)) continue
      const found = rejected(output.swift, output, errors)
      if (!errors.length || pass === passes || !found.size)
        return { output, errors, file, exclude, warm, imports }
      for (const [key, reason] of found) exclude.set(key, reason)
    }
  }
  const result = await generate(
    await importClosure(
      sdkModuleImports(module, platform),
      appleSdkTargets[platform].sdks[0],
    ),
  )
  for (const [from, to] of imports) prepared.imports.set(from, to)
  // a table that will not compile without its gated frameworks imports them all
  if (!result.output.gated.length || !(await typecheck([file], [], platform)).length)
    return result
  return generate()
}

import { createHash } from 'node:crypto'
import {
  closeSync,
  constants,
  copyFileSync,
  existsSync,
  fsyncSync,
  mkdirSync,
  mkdtempDisposableSync,
  statSync,
  openSync,
  readFileSync,
  readSync,
  realpathSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { dirname, isAbsolute, join } from 'node:path'
import { renameRetryingSync } from '../../../one-bundler/src/hostFiles'
import { posixSeparators } from '../../../one-bundler/src/hostPaths'
import { usdHeaders } from '../../scripts/canvaskit-build-utils'
import { sha256 } from '../build/file-hash'
import { dependencyPaths } from '../build/store'
import {
  nativeSkiaInputPrefixes,
  nativeSkiaLayoutKey,
  type NativeSkiaInputs,
} from './nativeSkia'
import { isImmutableSdkHeader } from './sdkHeaders'

// wasm, ELF, Mach-O (thin and fat) and LLVM bitcode (bare and wrapped) objects.
// a crash after a rename but before its data reached disk leaves an all-zero file
const OBJECT_MAGICS = [
  '0061736d',
  '7f454c46',
  'cffaedfe',
  'cefaedfe',
  'cafebabe',
  '4243c0de',
  'dec0170b',
]

function isObjectFile(path: string): boolean {
  let fd: number
  try {
    fd = openSync(path, 'r')
  } catch {
    return false
  }
  try {
    const head = Buffer.alloc(4)
    return (
      readSync(fd, head, 0, 4, 0) === 4 && OBJECT_MAGICS.includes(head.toString('hex'))
    )
  } finally {
    closeSync(fd)
  }
}

// a cache entry is renamed into place only once its bytes are on disk
export function publishDurably(from: string, to: string, suffix: string) {
  copyFileSync(from, to + suffix, constants.COPYFILE_FICLONE)
  const fd = openSync(to + suffix, 'r+')
  try {
    fsyncSync(fd)
  } finally {
    closeSync(fd)
  }
  renameSync(to + suffix, to)
}

export function sharedClosureCacheDir(subdir: string): string {
  const rawBuildersRoot = process.env.CONTRAST_BUILDERS_ROOT?.trim()
  // ignore a macOS /Users/... path forwarded into a Linux remote shell (or vice versa)
  const validBuildersRoot =
    rawBuildersRoot &&
    !(process.platform === 'linux' && rawBuildersRoot.startsWith('/Users/')) &&
    !(process.platform === 'darwin' && rawBuildersRoot.startsWith('/home/'))
      ? rawBuildersRoot
      : null
  return join(validBuildersRoot || join(homedir(), 'builders'), 'cache', subdir)
}

type PathToken = readonly [root: string, token: string]

const realPathOf = (path: string) => (existsSync(path) ? realpathSync(path) : path)

// a build's roots stand as tokens in what a cache keys, each by its own and its real name,
// in the `/` form a path takes on every host
export function portablePaths(
  tokens: readonly PathToken[],
  realPath: (path: string) => string = realPathOf,
) {
  const forms = tokens.flatMap(([root, token]): PathToken[] => {
    if (!root) return []
    const path = posixSeparators(root)
    const real = posixSeparators(realPath(root))
    return real === path
      ? [[path, token]]
      : [
          [path, token],
          [real, token],
        ]
  })
  // perf: match the nested engine directory before its output root so CLI and app builds share objects.
  const longestFirst = [...forms].sort(([a], [b]) => b.length - a.length)
  return {
    tokenize: (value: string) =>
      longestFirst.reduce(
        (next, [root, token]) => next.replaceAll(root, token),
        posixSeparators(value),
      ),
    // clang records relative includes verbatim, including their dot segments.
    resolve: (value: string) => {
      const form = forms.find(
        ([, token]) => value === token || value.startsWith(token + '/'),
      )
      return form ? form[0] + value.slice(form[1].length) : value
    },
  }
}

export function nativeBuildJobs() {
  return Math.max(
    1,
    Number(process.env.TM_EXEC_CPU_CORES) ||
      Number(process.env.CONTRAST_HEAVY_CPU_CORES) ||
      Number(process.env.JOBS) ||
      availableParallelism(),
  )
}

type ObjectCompiler = {
  output: string
  repo: string
  compiler: string
  version: string
  mode: string
  cwd?: string
  skia?: NativeSkiaInputs
  portablePrefixes?: Array<[string, string]>
  run(command: string, args: string[]): Promise<void>
}

// clang resolves symlinks before .., so path.resolve can select a different header.
function dependencyPath(path: string, cwd: string) {
  return posixSeparators(isAbsolute(path) ? path : cwd + '/' + path)
}

function compilerIdentity(compiler: string) {
  const environment = [
    process.env.CPATH,
    process.env.CPLUS_INCLUDE_PATH,
    process.env.C_INCLUDE_PATH,
    process.env.OBJC_INCLUDE_PATH,
    process.env.OBJCPLUS_INCLUDE_PATH,
    process.env.SDKROOT,
    process.env.DEVELOPER_DIR,
    process.env.MACOSX_DEPLOYMENT_TARGET,
    process.env.EMCC_CFLAGS,
  ]
  return environment.some(Boolean) ? JSON.stringify([compiler, ...environment]) : compiler
}

function dependencyDigests(resolvePath: (path: string) => string) {
  const files = new Map<string, { signature: string; digest: string }>()
  function digestFile(path: string, started?: number) {
    const stat = statSync(path, { throwIfNoEntry: false })
    // clang may have read different bytes than those on disk at publication.
    if (!stat?.isFile() || (started !== undefined && stat.ctimeMs >= started)) return ''
    const signature = [stat.dev, stat.ino, stat.size, stat.ctimeMs, stat.mtimeMs].join(
      ':',
    )
    const previous = files.get(path)
    if (previous?.signature === signature) return previous.digest
    const digest = createHash('sha256').update(readFileSync(path)).digest('hex')
    files.set(path, { signature, digest })
    return digest
  }
  function sharedDigest(sourceKey: string, normDeps: string[], started?: number) {
    if (!normDeps.length) return ''
    const hash = createHash('sha256').update(sourceKey)
    for (const name of normDeps) {
      const path = resolvePath(name)
      const digest = isImmutableSdkHeader(path) ? 'sdk' : digestFile(path, started)
      if (!digest) return ''
      hash.update('\0').update(name).update('\0').update(digest)
    }
    return hash.digest('hex')
  }
  return { digestFile, sharedDigest }
}

export function createObjectCompiler({
  output,
  repo,
  compiler,
  version,
  mode,
  cwd,
  skia,
  portablePrefixes = [],
  run,
}: ObjectCompiler) {
  const sharedCacheRoot = sharedClosureCacheDir('peach-closure-objects')

  const cachePrefixes = skia
    ? [...portablePrefixes, ...nativeSkiaInputPrefixes(skia)]
    : portablePrefixes
  const roots: PathToken[] = [
    [output, '<out>'],
    [repo, '<repo>'],
  ]
  const buildPaths = portablePaths([...roots, ...portablePrefixes])
  const cachePaths = portablePaths([...roots, ...cachePrefixes])
  const normalizeBuildPath = buildPaths.tokenize
  const normalizeCachePath = cachePaths.tokenize
  const resolveBuildPath = cachePaths.resolve
  const { digestFile, sharedDigest } = dependencyDigests(resolveBuildPath)

  function isSharedManifest(value: unknown): value is { deps: string[]; digest: string } {
    return (
      typeof value === 'object' &&
      value !== null &&
      'digest' in value &&
      typeof value.digest === 'string' &&
      'deps' in value &&
      Array.isArray(value.deps) &&
      value.deps.every((item): item is string => typeof item === 'string')
    )
  }

  const compilerKey = compilerIdentity(normalizeBuildPath(compiler))
  const headers = usdHeaders(join(repo, 'packages/peach-engine'))
  return async (
    source: string,
    object: string,
    sourceFlags: string[],
    extraFlags: string[],
  ) => {
    // -MMD leaves headers found through -isystem out of the depfile, so an edit to
    // one would reuse an object built against its old layout.
    const systemIncludes =
      process.env.CPLUS_INCLUDE_PATH ||
      process.env.C_INCLUDE_PATH ||
      process.env.OBJC_INCLUDE_PATH ||
      process.env.OBJCPLUS_INCLUDE_PATH ||
      [...sourceFlags, ...extraFlags].some((flag) => flag.startsWith('-isystem'))
    const sourceExtra = systemIncludes ? [...extraFlags, '-MD'] : extraFlags
    const dependencies = object + '.d'
    const receipt = object + '.inputs'
    const flags = headers.inputs(sourceFlags)
    const normFlags = flags.map(normalizeBuildPath)
    const normExtra = sourceExtra.map(normalizeBuildPath)
    const normSource = normalizeBuildPath(source)
    const sourcePath = posixSeparators(source)
    const identityFromPaths = (paths: string[], started?: number) => {
      if (!paths.includes(sourcePath)) return ''
      const hash = createHash('sha256').update(
        JSON.stringify([compilerKey, version, normFlags, normExtra]),
      )
      for (const path of paths) {
        if (isImmutableSdkHeader(path)) {
          hash.update(normalizeBuildPath(path)).update('\0sdk\0')
          continue
        }
        const digest = digestFile(path, started)
        if (!digest) return ''
        hash.update(normalizeBuildPath(path)).update('\0').update(digest)
      }
      return paths.length ? hash.digest('hex') : ''
    }
    const readDependencies = () =>
      existsSync(dependencies)
        ? dependencyPaths(dependencies).map((dep) => {
            const resolved = resolveBuildPath(dep)
            return cwd ? dependencyPath(resolved, cwd) : resolved
          })
        : []
    const writeDependencies = (paths: string[]) =>
      writeFileSync(
        dependencies,
        `${object}: ${paths.map((path) => path.replaceAll(' ', '\\ ')).join(' ')}\n`,
      )
    const identity = () => identityFromPaths(readDependencies())
    const previous = identity()
    if (
      previous &&
      isObjectFile(object) &&
      existsSync(receipt) &&
      readFileSync(receipt, 'utf8') === previous
    ) {
      return false
    }
    // rewriting a file in place waits on its old blocks, up to a second each on a busy disk.
    for (const stale of [receipt, object, dependencies]) rmSync(stale, { force: true })
    const sourceDigest = digestFile(source)
    const legacyKey = createHash('sha256')
      .update(
        JSON.stringify([2, mode, compilerKey, version, normFlags, normExtra, normSource]),
      )
      .update('\0')
      .update(sourceDigest)
      .digest('hex')
    const sourceKey = skia
      ? createHash('sha256')
          .update(
            JSON.stringify([
              3,
              mode,
              compilerKey,
              version,
              flags.map(normalizeCachePath),
              sourceExtra.map(normalizeCachePath),
              normalizeCachePath(source),
              nativeSkiaLayoutKey(skia),
            ]),
          )
          .update('\0')
          .update(sourceDigest)
          .digest('hex')
      : legacyKey
    const started = Date.now()
    const restore = (digest: string, deps: string[]) => {
      if (!digest) return false
      const cachedObject = join(sharedCacheRoot, digest.slice(0, 2), `${digest}.o`)
      if (!isObjectFile(cachedObject)) return false
      const resolved = deps.map(resolveBuildPath)
      const inputs = identityFromPaths(resolved, started)
      if (!inputs) return false
      copyFileSync(cachedObject, object, constants.COPYFILE_FICLONE)
      writeDependencies(resolved.map(normalizeBuildPath))
      writeFileSync(receipt, inputs)
      return true
    }
    let changedHeaders = false
    for (const key of skia ? [sourceKey, legacyKey] : [sourceKey]) {
      const manifestPath = join(sharedCacheRoot, key.slice(0, 2), `${key}.json`)
      if (!existsSync(manifestPath)) continue
      let parsed: unknown
      try {
        parsed = JSON.parse(readFileSync(manifestPath, 'utf8'))
      } catch {
        parsed = null
      }
      const cacheSource = key === sourceKey ? normalizeCachePath(source) : normSource
      if (isSharedManifest(parsed) && parsed.deps.includes(cacheSource)) {
        const digest = sharedDigest(key, parsed.deps)
        if (restore(digest, parsed.deps)) return false
        if (key === sourceKey && digest !== parsed.digest) changedHeaders = true
      }
    }
    // another branch may have replaced the dep list without evicting the object.
    // ask the compiler which headers this checkout uses before generating code.
    if (changedHeaders) {
      await run(compiler, [
        ...sourceFlags,
        ...extraFlags,
        systemIncludes ? '-M' : '-MM',
        '-MF',
        dependencies,
        '-MT',
        object,
        source,
      ])
      const deps = readDependencies().map(normalizeCachePath)
      if (restore(sharedDigest(sourceKey, deps, started), deps)) return false
    }
    await run(compiler, [
      ...sourceFlags,
      ...sourceExtra,
      ...(systemIncludes ? [] : ['-MMD']),
      '-MF',
      dependencies,
      '-c',
      source,
      '-o',
      object,
    ])
    const depPaths = readDependencies()
    const compiledIdentity = identityFromPaths(depPaths, started)
    writeFileSync(receipt, compiledIdentity)
    writeDependencies(depPaths.map((path) => normalizeBuildPath(path)))
    if (!compiledIdentity) return true
    const normDeps = depPaths.map(normalizeCachePath)
    const digest = sharedDigest(sourceKey, normDeps, started)
    if (digest) {
      const objDir = join(sharedCacheRoot, digest.slice(0, 2))
      const metaDir = join(sharedCacheRoot, sourceKey.slice(0, 2))
      const manifestPath = join(metaDir, `${sourceKey}.json`)
      mkdirSync(objDir, { recursive: true })
      mkdirSync(metaDir, { recursive: true })
      const cachedObject = join(objDir, `${digest}.o`)
      const suffix = `.${process.pid}.${Math.random().toString(36).slice(2)}`
      if (!isObjectFile(cachedObject)) publishDurably(object, cachedObject, suffix)
      writeFileSync(manifestPath + suffix, JSON.stringify({ deps: normDeps, digest }))
      renameRetryingSync(manifestPath + suffix, manifestPath)
    }
    return true
  }
}

type SyntaxChecker = {
  output: string
  repo: string
  compiler: string
  version: string
  mode: string
  layoutDigest: string
  portablePrefixes?: Array<[string, string]>
  run(command: string, args: string[]): Promise<void>
}

function isSyntaxManifest(value: unknown): value is { depSets: string[][] } {
  return (
    typeof value === 'object' &&
    value !== null &&
    'depSets' in value &&
    Array.isArray(value.depSets) &&
    value.depSets.every(
      (set) =>
        Array.isArray(set) &&
        set.every((item): item is string => typeof item === 'string'),
    )
  )
}

export function createSyntaxChecker({
  output,
  repo,
  compiler,
  version,
  mode,
  layoutDigest,
  portablePrefixes = [],
  run,
}: SyntaxChecker) {
  const sharedCacheRoot = sharedClosureCacheDir('peach-closure-syntax')
  const cachePaths = portablePaths([
    ...portablePrefixes,
    [output, '<out>'],
    [repo, '<repo>'],
  ])
  const normalizeCachePath = cachePaths.tokenize
  const resolveBuildPath = cachePaths.resolve
  const { digestFile, sharedDigest } = dependencyDigests(resolveBuildPath)

  const compilerKey = compilerIdentity(
    normalizeCachePath(Bun.which(compiler) ?? compiler),
  )
  const headers = usdHeaders(join(repo, 'packages/peach-engine'))
  return async (source: string, args: string[], depfile: string): Promise<boolean> => {
    const normSource = normalizeCachePath(source)
    const sourceDigest = digestFile(source)
    const sourceKey = createHash('sha256')
      .update(
        JSON.stringify([
          2,
          mode,
          compilerKey,
          version,
          headers.inputs(args).map(normalizeCachePath),
          normSource,
          layoutDigest,
        ]),
      )
      .update('\0')
      .update(sourceDigest)
      .digest('hex')
    const metaDir = join(sharedCacheRoot, sourceKey.slice(0, 2))
    const manifestPath = join(metaDir, `${sourceKey}.json`)
    let existingDepSets: string[][] = []
    if (existsSync(manifestPath)) {
      let parsed: unknown
      try {
        parsed = JSON.parse(readFileSync(manifestPath, 'utf8'))
      } catch {
        parsed = null
      }
      if (isSyntaxManifest(parsed)) {
        existingDepSets = parsed.depSets
        for (const deps of existingDepSets) {
          if (!deps.includes(normSource)) continue
          const digest = sharedDigest(sourceKey, deps)
          if (
            digest &&
            existsSync(join(sharedCacheRoot, digest.slice(0, 2), `${digest}.ok`))
          )
            return false
        }
      }
    }
    const started = Date.now()
    await run(compiler, [...args, '-MD', '-MF', depfile, source])
    if (!existsSync(depfile)) return true
    const depPaths = [
      ...new Set(
        dependencyPaths(depfile).map((dep) => dependencyPath(dep, process.cwd())),
      ),
    ]
    const normDeps = depPaths.map(normalizeCachePath)
    if (!normDeps.includes(normSource)) return true
    const digest = sharedDigest(sourceKey, normDeps, started)
    if (!digest) return true
    const okDir = join(sharedCacheRoot, digest.slice(0, 2))
    const okPath = join(okDir, `${digest}.ok`)
    const suffix = `.${process.pid}.${Math.random().toString(36).slice(2)}`
    mkdirSync(okDir, { recursive: true })
    if (!existsSync(okPath)) {
      writeFileSync(okPath + suffix, '')
      renameRetryingSync(okPath + suffix, okPath)
    }
    const serialized = JSON.stringify(normDeps)
    const nextDepSets = [
      normDeps,
      ...existingDepSets.filter((entry) => JSON.stringify(entry) !== serialized),
    ].slice(0, 4)
    mkdirSync(metaDir, { recursive: true })
    writeFileSync(manifestPath + suffix, JSON.stringify({ depSets: nextDepSets }))
    renameRetryingSync(manifestPath + suffix, manifestPath)
    return true
  }
}

function isWasmLinkMeta(
  value: unknown,
): value is { wasmSha256: string; brotliBytes?: number } {
  return (
    typeof value === 'object' &&
    value !== null &&
    'wasmSha256' in value &&
    typeof value.wasmSha256 === 'string' &&
    (!('brotliBytes' in value) ||
      value.brotliBytes === undefined ||
      (typeof value.brotliBytes === 'number' &&
        Number.isSafeInteger(value.brotliBytes) &&
        value.brotliBytes > 0))
  )
}

export function readWasmLinkCache(
  key: string,
  destination: string,
): { brotliBytes?: number } | null {
  const dir = join(sharedClosureCacheDir('peach-closure-links'), key.slice(0, 2))
  const metaPath = join(dir, `${key}.json`)
  const wasmPath = join(dir, `${key}.wasm`)
  if (!existsSync(metaPath) || !existsSync(wasmPath)) return null
  let parsed: unknown
  try {
    parsed = JSON.parse(readFileSync(metaPath, 'utf8'))
  } catch {
    return null
  }
  if (!isWasmLinkMeta(parsed)) return null
  // a concurrent publish may replace the cache path between validation and copy.
  using stage = mkdtempDisposableSync(join(dirname(destination), '.link-'))
  const copy = join(stage.path, 'module.wasm')
  copyFileSync(wasmPath, copy, constants.COPYFILE_FICLONE)
  if (sha256(copy) !== parsed.wasmSha256) return null
  renameRetryingSync(copy, destination)
  return { brotliBytes: parsed.brotliBytes }
}

export function writeWasmLinkCache(
  key: string,
  binary: string,
  wasmSha256: string,
  brotliBytes?: number,
): void {
  const dir = join(sharedClosureCacheDir('peach-closure-links'), key.slice(0, 2))
  const metaPath = join(dir, `${key}.json`)
  const wasmPath = join(dir, `${key}.wasm`)
  mkdirSync(dir, { recursive: true })
  const suffix = `.${process.pid}.${Math.random().toString(36).slice(2)}`
  const haveWasm = existsSync(wasmPath) && sha256(wasmPath) === wasmSha256
  if (!haveWasm) publishDurably(binary, wasmPath, suffix)
  writeFileSync(
    metaPath + suffix,
    JSON.stringify({
      wasmSha256,
      ...(brotliBytes !== undefined ? { brotliBytes } : {}),
    }),
  )
  renameRetryingSync(metaPath + suffix, metaPath)
}

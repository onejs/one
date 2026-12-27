import { createHash } from 'node:crypto'
import {
  closeSync,
  constants,
  copyFileSync,
  existsSync,
  fsyncSync,
  mkdirSync,
  openSync,
  readFileSync,
  readSync,
  realpathSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { join } from 'node:path'
import { renameRetryingSync } from '../../../one-bundler/src/hostFiles'
import { posixSeparators } from '../../../one-bundler/src/hostPaths'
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
function publishDurably(from: string, to: string, suffix: string) {
  copyFileSync(from, to + suffix, constants.COPYFILE_FICLONE)
  const fd = openSync(to + suffix, 'r+')
  try {
    fsyncSync(fd)
  } finally {
    closeSync(fd)
  }
  renameSync(to + suffix, to)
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
  return {
    tokenize: (value: string) =>
      forms.reduce(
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
  skia?: NativeSkiaInputs
  portablePrefixes?: Array<[string, string]>
  run(command: string, args: string[]): Promise<void>
}

export function createObjectCompiler({
  output,
  repo,
  compiler,
  version,
  mode,
  skia,
  portablePrefixes = [],
  run,
}: ObjectCompiler) {
  const rawBuildersRoot = process.env.CONTRAST_BUILDERS_ROOT?.trim()
  // ignore a macOS /Users/... path forwarded into a Linux remote shell (or vice versa)
  const validBuildersRoot =
    rawBuildersRoot &&
    !(process.platform === 'linux' && rawBuildersRoot.startsWith('/Users/')) &&
    !(process.platform === 'darwin' && rawBuildersRoot.startsWith('/home/'))
      ? rawBuildersRoot
      : null
  const sharedCacheRoot = join(
    validBuildersRoot || join(homedir(), 'builders'),
    'cache/peach-closure-objects',
  )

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
  const fileDigestCache = new Map<string, string>()

  function digestFile(path: string): string {
    const cached = fileDigestCache.get(path)
    if (cached !== undefined) return cached
    if (!existsSync(path)) {
      fileDigestCache.set(path, '')
      return ''
    }
    const value = createHash('sha256').update(readFileSync(path)).digest('hex')
    fileDigestCache.set(path, value)
    return value
  }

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

  const compilerKey = normalizeBuildPath(compiler)
  return async (
    source: string,
    object: string,
    sourceFlags: string[],
    extraFlags: string[],
  ) => {
    // -MMD leaves headers found through -isystem out of the depfile, so an edit to
    // one would reuse an object built against its old layout.
    const systemIncludes = [...sourceFlags, ...extraFlags].includes('-isystem')
    const sourceExtra = systemIncludes ? [...extraFlags, '-MD'] : extraFlags
    const dependencies = object + '.d'
    const receipt = object + '.inputs'
    const normFlags = sourceFlags.map(normalizeBuildPath)
    const normExtra = sourceExtra.map(normalizeBuildPath)
    const normSource = normalizeBuildPath(source)
    const sourcePath = posixSeparators(source)
    const identityFromPaths = (paths: string[]) => {
      if (!paths.includes(sourcePath)) return ''
      const hash = createHash('sha256').update(
        JSON.stringify([compilerKey, version, normFlags, normExtra]),
      )
      for (const path of paths) {
        if (isImmutableSdkHeader(path)) {
          hash.update(normalizeBuildPath(path)).update('\0sdk\0')
          continue
        }
        const digest = digestFile(path)
        if (!digest) return ''
        hash.update(normalizeBuildPath(path)).update('\0').update(digest)
      }
      return paths.length ? hash.digest('hex') : ''
    }
    const readDependencies = () =>
      existsSync(dependencies) ? dependencyPaths(dependencies).map(resolveBuildPath) : []
    const writeDependencies = (paths: string[]) =>
      writeFileSync(
        dependencies,
        `${object}: ${paths.map((path) => path.replaceAll(' ', '\\ ')).join(' ')}\n`,
      )
    const identity = () => identityFromPaths(readDependencies())
    const sharedDigest = (sourceKey: string, normDeps: string[]) => {
      if (!normDeps.length) return ''
      const hash = createHash('sha256').update(sourceKey)
      for (const normPath of normDeps) {
        const realPath = resolveBuildPath(normPath)
        if (isImmutableSdkHeader(realPath)) {
          hash.update('\0').update(normPath).update('\0sdk')
          continue
        }
        const digest = digestFile(realPath)
        if (!digest) return ''
        hash.update('\0').update(normPath).update('\0').update(digest)
      }
      return hash.digest('hex')
    }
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
              sourceFlags.map(normalizeCachePath),
              sourceExtra.map(normalizeCachePath),
              normalizeCachePath(source),
              nativeSkiaLayoutKey(skia),
            ]),
          )
          .update('\0')
          .update(sourceDigest)
          .digest('hex')
      : legacyKey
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
        const cachedObject = digest
          ? join(sharedCacheRoot, digest.slice(0, 2), `${digest}.o`)
          : ''
        // manifestPath holds the latest branch's dep list for sourceKey, so
        // another branch can overwrite parsed.digest while older <digest>.o
        // objects remain valid on disk for exact (sourceKey, deps) bytes.
        if (digest && isObjectFile(cachedObject)) {
          const resolvedDeps = parsed.deps.map(resolveBuildPath)
          copyFileSync(cachedObject, object, constants.COPYFILE_FICLONE)
          writeDependencies(resolvedDeps.map((path) => normalizeBuildPath(path)))
          writeFileSync(receipt, identityFromPaths(resolvedDeps))
          return false
        }
      }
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
    writeFileSync(receipt, identityFromPaths(depPaths))
    writeDependencies(depPaths.map((path) => normalizeBuildPath(path)))
    const normDeps = depPaths.map(normalizeCachePath)
    const digest = sharedDigest(sourceKey, normDeps)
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

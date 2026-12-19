import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, join, relative, resolve } from 'node:path'

const repoRoot = resolve(import.meta.dirname, '../../../..')
const SWIFT_MODULE_SUFFIXES = [
  '.o',
  '.o.inputs',
  '.swiftmodule',
  '.swiftinterface',
  '-Swift.h',
  '.swiftdoc',
  '.swiftsourceinfo',
  '.abi.json',
] as const

function isImmutableSwiftSdkDep(path: string): boolean {
  return (
    path.includes('.sdk/System/Library/') ||
    path.includes('.sdk/usr/include/') ||
    path.includes('.sdk/usr/lib/') ||
    path.includes('/Toolchains/XcodeDefault.xctoolchain/usr/include/') ||
    path.includes('/Toolchains/XcodeDefault.xctoolchain/usr/lib/')
  )
}

function swiftDependencyPaths(file: string): string[] {
  const text = readFileSync(file, 'utf8').replaceAll(/\\\r?\n/g, ' ')
  const paths = new Set<string>()
  for (const line of text.split(/\r?\n/)) {
    const colon = line.indexOf(': ')
    if (colon < 0) continue
    for (const encoded of line.slice(colon + 2).match(/(?:\\.|[^\s])+/g) ?? []) {
      paths.add(encoded.replaceAll(/\\(.)/g, '$1'))
    }
  }
  return [...paths].sort()
}

function isSharedSwiftManifest(
  value: unknown,
): value is { deps: string[]; digest: string } {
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

export type SwiftToolchain = {
  sdk: string
  sdkPath: string
  target: string
  optimizeSwift: boolean
  debugLines: boolean
  run: (command: string, args: string[]) => Promise<void>
}

export function portablePath(value: string, root: string) {
  return root && value.includes(root)
    ? value
        .split(root + '/')
        .join('')
        .split(root)
        .join('.')
    : value
}

export function relocate(path: string, fromRoot: string, toRoot: string) {
  return fromRoot && path.includes(fromRoot) ? path.split(fromRoot).join(toRoot) : path
}

function copySwiftModule(fromPrefix: string, toPrefix: string) {
  for (const suffix of SWIFT_MODULE_SUFFIXES) {
    const source = fromPrefix + suffix
    if (existsSync(source))
      copyFileSync(source, toPrefix + suffix, constants.COPYFILE_FICLONE)
  }
}

// a module built by another swiftc cannot be imported, and flags and SDK settings alone do
// not name the compiler, so its version is part of every receipt
const compilerVersions = new Map<string, string>()
function swiftCompilerVersion(sdk: string) {
  let version = compilerVersions.get(sdk)
  if (version === undefined) {
    const probe = spawnSync('xcrun', ['--sdk', sdk, 'swiftc', '--version'], {
      encoding: 'utf8',
      windowsHide: true,
    })
    if (probe.status !== 0) throw new Error(probe.stderr)
    version = probe.stdout
    compilerVersions.set(sdk, version)
  }
  return version
}

function swiftReceipt(
  fileRoot: string,
  cacheRoot: string,
  sources: string[],
  flags: string[],
  headers: string[],
  extra: string,
) {
  const hash = createHash('sha256').update(extra)
  hash.update(
    JSON.stringify(
      flags.map((flag) => portablePath(relocate(flag, cacheRoot, fileRoot), fileRoot)),
    ),
  )
  for (const source of [...new Set(sources)].sort()) {
    const rel = source.startsWith(cacheRoot + '/')
      ? relative(cacheRoot, source)
      : basename(source)
    const file = relocate(source, cacheRoot, fileRoot)
    if (!existsSync(file)) return ''
    hash.update(rel).update('\0').update(readFileSync(file))
  }
  for (const header of headers) {
    const file = relocate(header, cacheRoot, fileRoot)
    if (!existsSync(file)) return ''
    hash.update(portablePath(file, fileRoot)).update('\0').update(readFileSync(file))
  }
  return hash.digest('hex')
}

export function swiftCompilerFlags(
  toolchain: SwiftToolchain,
  optimization: '-O' | '-Osize',
) {
  return [
    '--sdk',
    toolchain.sdk,
    'swiftc',
    '-sdk',
    toolchain.sdkPath,
    '-target',
    toolchain.target,
    '-swift-version',
    '5',
    toolchain.optimizeSwift ? optimization : '-Onone',
    ...(toolchain.debugLines ? ['-gline-tables-only'] : []),
    '-parse-as-library',
  ]
}

export function swiftSDKConditions(sdkSettings: string) {
  // one guards newer APIs using the SDK versions defined by its podspec
  const version: unknown = JSON.parse(sdkSettings).Version
  if (typeof version !== 'string')
    throw new Error('missing version in Swift SDK settings')
  const [sdkMajor = 0, sdkMinor = 0] = version.split('.').map(Number)
  return (source: string) =>
    [...source.matchAll(/\bONE_IOS_(\d+)(?:_(\d+))?_SDK\b/g)]
      .filter(
        ([, major, minor = '0']) =>
          Number(major) < sdkMajor ||
          (Number(major) === sdkMajor && Number(minor) <= sdkMinor),
      )
      .map(([condition]) => condition)
}

export async function swiftModule(
  toolchain: SwiftToolchain,
  directory: string,
  name: string,
  sources: string[],
  flags: string[],
  headers: string[],
  optimization: '-O' | '-Osize' = '-O',
  previousRoots: readonly string[] = [],
  cacheRoot: string = directory,
) {
  const sdkSettings = readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8')
  const sdkConditions = swiftSDKConditions(sdkSettings)
  const conditions = new Set<string>()
  const inputs = [...new Set(sources)].map((source) => {
    const bytes = readFileSync(source)
    for (const condition of sdkConditions(bytes.toString('utf8')))
      conditions.add(condition)
    const key = source.startsWith(cacheRoot + '/')
      ? relative(cacheRoot, source)
      : basename(source)
    const identity = createHash('sha256').update(key).update(bytes).digest('hex')
    const folder = join(directory, 'swift-inputs', identity)
    const path = join(folder, basename(source))
    mkdirSync(folder, { recursive: true })
    if (!existsSync(path)) writeFileSync(path, bytes)
    return path
  })
  const object = join(directory, name + '.o')
  const compiler = swiftCompilerFlags(toolchain, optimization)
  const extra = JSON.stringify([
    compiler.map((flag) => (flag === toolchain.sdkPath ? '<sdk>' : flag)),
    name,
    [...conditions].sort(),
    sdkSettings,
    swiftCompilerVersion(toolchain.sdk),
  ])
  const identity = swiftReceipt(cacheRoot, cacheRoot, sources, flags, headers, extra)
  // App Intents metadata needs the constants from this exact compilation.
  // They live outside the module cache, so only reuse a verified local pair.
  const valuesIndex = flags.indexOf('-emit-const-values-path')
  const values = valuesIndex < 0 ? undefined : flags[valuesIndex + 1]
  const receiptValue = () =>
    values
      ? identity + ':' + createHash('sha256').update(readFileSync(values)).digest('hex')
      : identity
  const receipt = object + '.inputs'
  // a reused compile must hold every output this one writes
  const interfaceRequested = flags.includes('-emit-module-interface-path')
  const compiled = (prefix: string) =>
    existsSync(prefix + '.o') &&
    (!interfaceRequested || existsSync(prefix + '.swiftinterface'))
  if (
    compiled(join(directory, name)) &&
    existsSync(receipt) &&
    (!values || existsSync(values)) &&
    readFileSync(receipt, 'utf8') === receiptValue()
  )
    return object
  for (const previousRoot of values ? [] : previousRoots) {
    const previousPrefix = join(previousRoot, relative(cacheRoot, directory), name)
    const previousReceipt = previousPrefix + '.o.inputs'
    if (
      compiled(previousPrefix) &&
      existsSync(previousReceipt) &&
      readFileSync(previousReceipt, 'utf8') === identity
    ) {
      copySwiftModule(previousPrefix, join(directory, name))
      writeFileSync(receipt, identity)
      return object
    }
  }
  const absDir = resolve(directory)
  const absCacheRoot = resolve(cacheRoot)
  const realDir = existsSync(absDir) ? realpathSync(absDir) : absDir
  const realCacheRoot = existsSync(absCacheRoot)
    ? realpathSync(absCacheRoot)
    : absCacheRoot
  const realRepo = existsSync(repoRoot) ? realpathSync(repoRoot) : repoRoot
  const realSdk = existsSync(toolchain.sdkPath)
    ? realpathSync(toolchain.sdkPath)
    : toolchain.sdkPath
  const normalizeSharedPath = (value: string): string => {
    let next = value
      .replaceAll(absDir, '<out>')
      .replaceAll(realDir, '<out>')
      .replaceAll(absCacheRoot, '<cache>')
      .replaceAll(realCacheRoot, '<cache>')
      .replaceAll(repoRoot, '<repo>')
      .replaceAll(realRepo, '<repo>')
      .replaceAll(toolchain.sdkPath, '<sdk>')
      .replaceAll(realSdk, '<sdk>')
    if (directory !== absDir) next = next.replaceAll(directory, '<out>')
    if (cacheRoot !== absCacheRoot) next = next.replaceAll(cacheRoot, '<cache>')
    return next
  }
  const resolveSharedPath = (value: string): string => {
    if (value === '<out>' || value.startsWith('<out>/'))
      return absDir + value.slice('<out>'.length)
    if (value === '<cache>' || value.startsWith('<cache>/'))
      return absCacheRoot + value.slice('<cache>'.length)
    if (value === '<repo>' || value.startsWith('<repo>/'))
      return repoRoot + value.slice('<repo>'.length)
    if (value === '<sdk>' || value.startsWith('<sdk>/'))
      return toolchain.sdkPath + value.slice('<sdk>'.length)
    return value
  }
  const sharedCacheRoot = join(
    process.env.CONTRAST_BUILDERS_ROOT?.trim() || join(homedir(), 'builders'),
    'cache/peach-swift-modules',
  )
  const fileDigestCache = new Map<string, string>()
  const digestFile = (file: string): string => {
    const cached = fileDigestCache.get(file)
    if (cached !== undefined) return cached
    if (!existsSync(file)) {
      fileDigestCache.set(file, '')
      return ''
    }
    const value = createHash('sha256').update(readFileSync(file)).digest('hex')
    fileDigestCache.set(file, value)
    return value
  }
  const sharedSourceKey = (() => {
    if (values) return ''
    const hash = createHash('sha256')
      .update('peach-swift-module-v1\0')
      .update(extra)
      .update('\0')
      .update(JSON.stringify(flags.map(normalizeSharedPath)))
    for (const source of [...new Set(sources)].sort()) {
      const rel = source.startsWith(cacheRoot + '/')
        ? relative(cacheRoot, source)
        : basename(source)
      const digest = digestFile(source)
      if (!digest) return ''
      hash.update('\0s:').update(rel).update('\0').update(digest)
    }
    for (const header of headers) {
      const digest = digestFile(header)
      if (!digest) return ''
      hash.update('\0h:').update(normalizeSharedPath(header)).update('\0').update(digest)
    }
    return hash.digest('hex')
  })()
  const sharedDigest = (sourceKey: string, normDeps: string[]): string => {
    if (!sourceKey || !normDeps.length) return ''
    const hash = createHash('sha256').update(sourceKey)
    for (const normPath of normDeps) {
      const realPath = resolveSharedPath(normPath)
      if (isImmutableSwiftSdkDep(realPath)) {
        hash.update('\0').update(normPath).update('\0sdk')
        continue
      }
      const digest = digestFile(realPath)
      if (!digest) return ''
      hash.update('\0').update(normPath).update('\0').update(digest)
    }
    return hash.digest('hex')
  }
  const manifestPath = sharedSourceKey
    ? join(
        sharedCacheRoot,
        'manifests',
        sharedSourceKey.slice(0, 2),
        `${sharedSourceKey}.json`,
      )
    : ''
  if (manifestPath && existsSync(manifestPath)) {
    let parsed: unknown
    try {
      parsed = JSON.parse(readFileSync(manifestPath, 'utf8'))
    } catch {
      parsed = null
    }
    if (isSharedSwiftManifest(parsed)) {
      const digest = sharedDigest(sharedSourceKey, parsed.deps)
      const cachedDir = digest
        ? join(sharedCacheRoot, 'objects', digest.slice(0, 2), digest)
        : ''
      if (cachedDir && compiled(join(cachedDir, name))) {
        copySwiftModule(join(cachedDir, name), join(directory, name))
        writeFileSync(receipt, identity)
        return object
      }
    }
  }
  const moduleCache = join(directory, 'swift-module-cache', name)
  // copied build trees carry .pcm files bound to their old cache path, which fail generate-pch
  rmSync(moduleCache, { recursive: true, force: true })
  const depFile = join(directory, name + '.d')
  rmSync(depFile, { force: true })
  const args = [
    ...compiler,
    '-whole-module-optimization',
    '-module-name',
    name,
    '-module-cache-path',
    moduleCache,
    '-emit-module-path',
    join(directory, name + '.swiftmodule'),
    '-emit-objc-header-path',
    join(directory, name + '-Swift.h'),
    '-emit-dependencies',
    '-emit-object',
    ...flags,
    ...[...conditions].sort().flatMap((condition) => ['-D', condition]),
    ...inputs,
    '-o',
    object,
  ]
  if (values) rmSync(receipt, { force: true })
  await toolchain.run('xcrun', args)
  writeFileSync(receipt, receiptValue())
  if (manifestPath && existsSync(depFile)) {
    const selfOutputs = new Set(
      SWIFT_MODULE_SUFFIXES.flatMap((suffix) => [
        join(absDir, name + suffix),
        join(realDir, name + suffix),
      ]),
    )
    const moduleCachePrefix = join(absDir, 'swift-module-cache') + '/'
    const realModuleCachePrefix = join(realDir, 'swift-module-cache') + '/'
    const normDeps = [
      ...new Set(
        swiftDependencyPaths(depFile)
          .filter(
            (dep) =>
              !selfOutputs.has(dep) &&
              !dep.startsWith(moduleCachePrefix) &&
              !dep.startsWith(realModuleCachePrefix),
          )
          .map(normalizeSharedPath),
      ),
    ].sort()
    const digest = sharedDigest(sharedSourceKey, normDeps)
    if (digest) {
      const cachedDir = join(sharedCacheRoot, 'objects', digest.slice(0, 2), digest)
      const manifestDir = join(sharedCacheRoot, 'manifests', sharedSourceKey.slice(0, 2))
      mkdirSync(join(sharedCacheRoot, 'objects', digest.slice(0, 2)), { recursive: true })
      mkdirSync(manifestDir, { recursive: true })
      const suffix = `.${process.pid}.${Math.random().toString(36).slice(2)}`
      if (!existsSync(join(cachedDir, `${name}.o`))) {
        const staging = cachedDir + suffix
        mkdirSync(staging, { recursive: true })
        copySwiftModule(join(directory, name), join(staging, name))
        try {
          renameSync(staging, cachedDir)
        } catch {
          rmSync(staging, { recursive: true, force: true })
        }
      }
      writeFileSync(manifestPath + suffix, JSON.stringify({ deps: normDeps, digest }))
      renameSync(manifestPath + suffix, manifestPath)
    }
  }
  return object
}

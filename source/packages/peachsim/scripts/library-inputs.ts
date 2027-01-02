import { spawnSync } from 'node:child_process'
import { createHash, randomUUID } from 'node:crypto'
import {
  accessSync,
  type BigIntStats,
  closeSync,
  constants,
  type Dirent,
  fstatSync,
  lstatSync,
  mkdirSync,
  openSync,
  readFileSync,
  readdirSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { open } from 'node:fs/promises'
import { createRequire } from 'node:module'
import { homedir } from 'node:os'
import {
  basename,
  delimiter,
  dirname,
  isAbsolute,
  join,
  parse,
  relative,
  resolve,
  sep,
} from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import globalsPackage from '../../peach-globals/package.json' with { type: 'json' }
import {
  captureProofGlobRoots,
  captureProofResolutionDirectories,
} from './proof-resolution-inputs.ts'
import type { Metafile } from 'esbuild'

export type BuildInputResolution = {
  phase: 'node' | 'vite' | 'metro' | 'jest'
  importer: string | null
  specifier: string
  resolved: string | null
  conditions: string[]
  platform: string
}

export type BuildInputCommand = {
  command: string
  cwd: string
  resolved: string
  platform: string
  searchPath?: string
}

export type LibraryBuildInputs = {
  inputs: Record<string, string | null>
  directories: Record<string, string | null>
  outputs: Record<string, string>
}

export type ProducerBuildInputs = Pick<LibraryBuildInputs, 'inputs' | 'directories'> & {
  resolutions?: BuildInputResolution[]
  commands?: BuildInputCommand[]
}

declare global {
  var __peachNodeBuildInputs: ProducerBuildInputs | undefined
}

// select at the launch boundary, using the same cwd and PATH as spawn. the selected
// path is what to execute: shims and multicall tools dispatch on how they are invoked.
export function selectBuildCommand(
  command: string,
  cwd: string,
  searchPath = process.env.PATH ?? '/usr/bin:/bin',
): string {
  const candidates = command.includes('/')
    ? [resolve(cwd, command)]
    : searchPath.split(delimiter).map((entry) => resolve(cwd, entry, command))
  for (const candidate of candidates) {
    try {
      accessSync(candidate, constants.X_OK)
      if (statSync(candidate).isFile()) return candidate
    } catch {
      // an unavailable PATH candidate does not prevent a later one winning.
    }
  }
  throw new Error(`build command is unavailable: ${command}`)
}

// the canonical file whose bytes identify the selected command.
export function resolveBuildCommand(
  command: string,
  cwd: string,
  searchPath = process.env.PATH ?? '/usr/bin:/bin',
): string {
  return realpathSync.native(selectBuildCommand(command, cwd, searchPath))
}

export function mergeProducerBuildInputs(
  target: ProducerBuildInputs,
  source: ProducerBuildInputs,
): void {
  for (const field of ['inputs', 'directories'] satisfies ('inputs' | 'directories')[]) {
    for (const [path, hash] of Object.entries(source[field])) {
      if (path in target[field] && target[field][path] !== hash)
        throw new Error(`producer inputs disagree: ${path}`)
      target[field][path] = hash
    }
  }
  for (const resolution of source.resolutions ?? []) {
    const entries = (target.resolutions ??= [])
    entries.push(resolution)
  }
  for (const command of source.commands ?? []) {
    const entries = (target.commands ??= [])
    if (
      !entries.some(
        (entry) =>
          entry.command === command.command &&
          entry.cwd === command.cwd &&
          entry.resolved === command.resolved &&
          entry.platform === command.platform &&
          entry.searchPath === command.searchPath,
      )
    )
      entries.push(command)
  }
}

export type LibraryInputsRecord = LibraryBuildInputs & {
  version: 2
  compiler: [string, string, string]
  compilerOverride: string | null
  compilerPlatform: string
  environmentDigest: string
  lookupDirectories: string[]
  entries: Record<string, string>
}

export const CLI_BUILD_INPUTS = '.dist-cli-inputs.json'

const bunContentHasher =
  typeof Bun !== 'undefined' ? new Bun.CryptoHasher('sha256') : null

export function contentHash(contents: Uint8Array | string): string {
  if (bunContentHasher) {
    bunContentHasher.update(contents)
    return bunContentHasher.digest('hex')
  }
  return createHash('sha256').update(contents).digest('hex')
}

export function libraryBuildEnvironmentDigest(output: 'dist-lib' | 'dist-cli'): string {
  if (output === 'dist-lib') return contentHash('')
  return contentHash(
    process.env.CONTRAST_POSTHOG_API_KEY || process.env.VITE_POSTHOG_API_KEY || '',
  )
}

// a resident compiler hashes the same files for every graph and every rebuild. a file keeps
// its digest while its identity (inode, size, both timestamps) is unchanged, and a file
// rewritten while it was read is never remembered.
// keep the checkout's working set hot even with dozens of other builders on the host.
const FILE_HASH_SHARD_MAX_ENTRIES = 48_000
const FILE_HASH_SHARD_DIR = join(
  homedir(),
  '.cache/contrast-tasks/library-inputs-file-hash-v3',
)
const FILE_HASH_SHARD_TTL_MS = 24 * 60 * 60 * 1000
const WORKSPACE_BUCKET_RE =
  /^(.+?\/(?:builders\/ws|\.?worktrees|\.check-trees|actions-runner-[^/]+\/_work\/[^/]+|beast-work|\.beast-gate\/trees)\/[^/]+)(?:\/|$)/

type HashShard = {
  file: string
  entries: Map<string, { identity: string; hash: string }>
  dirty: boolean
}

const loadedShards = new Map<string, HashShard>()

function hashShard(path: string): HashShard | undefined {
  if (process.env.CONTRAST_NO_CHECK_CACHE === '1') return
  const workspace = WORKSPACE_BUCKET_RE.exec(path)?.[1] ?? ''
  const existing = loadedShards.get(workspace)
  if (existing) return existing
  const name = workspace ? contentHash(workspace).slice(0, 16) : 'shared'
  const file = join(FILE_HASH_SHARD_DIR, `${name}.json`)
  const shard: HashShard = { file, entries: new Map(), dirty: false }
  if (loadedShards.size === 0) process.once('exit', flushFileHashCache)
  loadedShards.set(workspace, shard)
  let raw: unknown
  try {
    raw = JSON.parse(readFileSync(file, 'utf8'))
  } catch {
    return shard
  }
  if (isRecord(raw)) {
    for (const [filePath, entry] of Object.entries(raw)) {
      if (
        Array.isArray(entry) &&
        entry.length === 2 &&
        typeof entry[0] === 'string' &&
        typeof entry[1] === 'string' &&
        entry[1].length === 64
      )
        shard.entries.set(filePath, { identity: entry[0], hash: entry[1] })
    }
  }
  return shard
}

function flushFileHashCache(): void {
  if (process.env.CONTRAST_NO_CHECK_CACHE === '1') return
  let pruned = false
  for (const shard of loadedShards.values()) {
    if (!shard.dirty) continue
    const tmp = `${shard.file}.${process.pid}.${randomUUID()}.tmp`
    try {
      mkdirSync(FILE_HASH_SHARD_DIR, { recursive: true })
      const entries: Record<string, [string, string]> = {}
      const items = [...shard.entries]
      for (const [key, entry] of items.slice(-FILE_HASH_SHARD_MAX_ENTRIES))
        entries[key] = [entry.identity, entry.hash]
      writeFileSync(tmp, JSON.stringify(entries), 'utf8')
      renameSync(tmp, shard.file)
      if (pruned) continue
      pruned = true
      const cutoff = Date.now() - FILE_HASH_SHARD_TTL_MS
      for (const name of readdirSync(FILE_HASH_SHARD_DIR)) {
        if (!/^[a-f0-9]{16}\.json$/.test(name)) continue
        const full = join(FILE_HASH_SHARD_DIR, name)
        const stat = statSync(full, { throwIfNoEntry: false })
        if (stat?.isFile() && stat.mtimeMs < cutoff) rmSync(full, { force: true })
      }
    } catch {
      rmSync(tmp, { force: true })
    }
  }
}

type FileStamp = {
  key: string
  identity: string
  shard: HashShard | undefined
}

function fileIdentity(stat: BigIntStats): string {
  return `${stat.dev}:${stat.ino}:${stat.birthtimeNs}:${stat.size}:${stat.mtimeNs}:${stat.ctimeNs}`
}

function fileStamp(path: string): FileStamp | null {
  const stat = statSync(path, { bigint: true, throwIfNoEntry: false })
  if (!stat?.isFile()) return null
  // installers can preserve mtime on a same-size edit. share a digest between
  // hardlinks only while the inode and both timestamps still match.
  return {
    key: stat.nlink > 1n ? `${stat.dev}:${stat.ino}` : path,
    identity: fileIdentity(stat),
    shard: hashShard(path),
  }
}

export function fileHash(path: string): string | null {
  const stamp = fileStamp(path)
  if (!stamp) return null
  const known = stamp.shard?.entries.get(stamp.key)
  if (known?.identity === stamp.identity) return known.hash
  let fd: number
  try {
    fd = openSync(path, 'r')
  } catch (error) {
    // another check's temporary file can go between its stat and this open
    if (Reflect.get(Object(error), 'code') === 'ENOENT') return null
    throw error
  }
  try {
    return hashReadFile(fd, stamp, readFileSync(fd))
  } finally {
    closeSync(fd)
  }
}

function hashReadFile(
  fd: number,
  { key, identity, shard }: FileStamp,
  bytes: Uint8Array,
): string {
  const hash = contentHash(bytes)
  // the path can move away and back while a cache directory is published.
  if (shard && fileIdentity(fstatSync(fd, { bigint: true })) === identity) {
    shard.entries.delete(key)
    shard.entries.set(key, { identity, hash })
    shard.dirty = true
  }
  return hash
}

// a concurrent cache publish can replace a file between verification and use.
export function readVerifiedBuildOutput(path: string, expected: string): Buffer | null {
  if (!statSync(path, { throwIfNoEntry: false })?.isFile()) return null
  const bytes = readFileSync(path)
  return contentHash(bytes) === expected ? bytes : null
}

const pendingFileHashes = new Map<string, { identity: string; hash: Promise<string> }>()

export async function fileHashAsync(path: string): Promise<string | null> {
  const stamp = fileStamp(path)
  if (!stamp) return null
  const known = stamp.shard?.entries.get(stamp.key)
  if (known?.identity === stamp.identity) return known.hash
  const pending = pendingFileHashes.get(path)
  if (pending?.identity === stamp.identity) return pending.hash
  const hash = open(path, 'r').then(async (file) => {
    try {
      return hashReadFile(file.fd, stamp, await file.readFile())
    } finally {
      await file.close()
    }
  })
  pendingFileHashes.set(path, { identity: stamp.identity, hash })
  try {
    return await hash
  } finally {
    if (pendingFileHashes.get(path)?.hash === hash) pendingFileHashes.delete(path)
  }
}

// retain the first digest: a loaded compiler cannot certify later disk edits.
export function captureLoadedCompilerInputs(
  entries: Iterable<string>,
  inputs: Record<string, string | null>,
): void {
  const require = createRequire(import.meta.url)
  // bun records native modules' parent without including them in its children.
  const childrenByParent = new Map<string, string[]>()
  for (const loaded of Object.values(require.cache)) {
    if (!loaded?.parent) continue
    const parent = loaded.parent.filename
    const children = childrenByParent.get(parent) ?? []
    children.push(loaded.filename)
    childrenByParent.set(parent, children)
  }
  const visited = new Set<string>()
  function capture(path: string): void {
    if (visited.has(path)) return
    visited.add(path)
    const loaded = require.cache[path]
    if (!loaded) throw new Error(`compiler module is not loaded: ${path}`)
    // runtime-provided modules have no separate file; bind them to the loader.
    const input = isAbsolute(path) ? path : process.execPath
    if (!(input in inputs)) {
      const hash = fileHash(input)
      if (hash === null) throw new Error(`compiler module is unavailable: ${input}`)
      inputs[input] = hash
    }
    // node's json module cache entries are leaves without a children array.
    if (path.endsWith('.json')) return
    // bun can label an imported module '.', while filename is its cache key.
    for (const child of loaded.children) capture(child.filename)
    for (const child of childrenByParent.get(path) ?? []) capture(child)
  }
  for (const entry of entries) capture(entry)
}

const repositoryRoot = resolve(import.meta.dirname, '../../..')

// build receipts, output directories and tool state may appear while another
// build resolves sources. sibling source files still belong in the inventory.
function isGeneratedRootEntry(entry: Dirent): boolean {
  const { name } = entry
  // a linked worktree has a .git file where a standalone checkout has a directory.
  if (name === '.git') return true
  if (/^\.dist-(?:lib|cli|web)-inputs\.json(?:\.tmp-\d+)?$/.test(name)) return true
  return (
    entry.isDirectory() &&
    (name.startsWith('.') ||
      name === 'dist' ||
      name.startsWith('dist-') ||
      name === 'test-results' ||
      name === 'playwright-report')
  )
}

// a node_modules directory holding only dot entries resolves nothing: tool
// state (.bin, .cache) that appears mid-build reads the same as an absent one,
// both as a parent's entry and as a captured lookup directory. links and files
// of that name keep their structural identity.
function isInertDependencyRoot(path: string): boolean {
  return (
    basename(path) === 'node_modules' &&
    lstatSync(path, { throwIfNoEntry: false })?.isDirectory() === true &&
    readdirSync(path).every((name) => name.startsWith('.'))
  )
}

const realRootCache = new Map<string, string>()

function cachedRealPath(target: string): string {
  let resolved = realRootCache.get(target)
  if (resolved === undefined) {
    resolved = realpathSync.native(target)
    realRootCache.set(target, resolved)
  }
  return resolved
}

export function resolveGitIndexPath(checkout: string): string | null {
  if (process.env.GIT_INDEX_FILE) return resolve(checkout, process.env.GIT_INDEX_FILE)
  if (process.env.GIT_DIR) return resolve(checkout, process.env.GIT_DIR, 'index')
  const marker = join(checkout, '.git')
  const stat = statSync(marker, { throwIfNoEntry: false })
  if (stat?.isDirectory()) return join(marker, 'index')
  if (!stat?.isFile()) return null
  const gitDir = /^gitdir: (.+)$/m.exec(readFileSync(marker, 'utf8'))?.[1]
  return gitDir ? resolve(checkout, gitDir, 'index') : null
}

// one collator orders every key; localeCompare builds a new one per comparison.
const keyCollator = new Intl.Collator()

type IgnoreStamp = { rules: string[]; inputs: string }
const hashedDirectories = new Map<
  string,
  { identity: string; hash: string | null; ignore: IgnoreStamp | undefined }
>()

function ignoreInputs(checkout: string, rules: string[]): string {
  const index = resolveGitIndexPath(checkout)
  return [
    index,
    index && fileStamp(index)?.identity,
    ...rules.map((rule) => fileStamp(join(checkout, rule))?.identity),
  ].join('\0')
}

function directoryCacheIdentity(path: string): string | null {
  const stat = statSync(path, { bigint: true, throwIfNoEntry: false })
  if (!stat?.isDirectory()) return null
  const nmStat = lstatSync(join(path, 'node_modules'), {
    bigint: true,
    throwIfNoEntry: false,
  })
  return `${fileIdentity(stat)}|${nmStat ? fileIdentity(nmStat) : 'none'}`
}

export function directoryHash(
  path: string,
  packageRoot: string,
  identityRoot: string = packageRoot,
  checkout = repositoryRoot,
): string | null {
  const identity = directoryCacheIdentity(path)
  if (identity === null) return null
  const cacheKey = `${path}\0${packageRoot}\0${identityRoot}\0${checkout}`
  const known = hashedDirectories.get(cacheKey)
  if (
    known?.identity === identity &&
    (!known.ignore || ignoreInputs(checkout, known.ignore.rules) === known.ignore.inputs)
  )
    return known.hash
  const inventory = directoryInventory(path, packageRoot, identityRoot, checkout)
  const hash =
    inventory && contentHash(JSON.stringify([inventory.identity, inventory.entries]))
  const ignore = inventory?.ignore
  if (ignore !== null && directoryCacheIdentity(path) === identity) {
    hashedDirectories.set(cacheKey, { identity, hash, ignore })
  }
  return hash
}

function directoryInventory(
  path: string,
  packageRoot: string,
  identityRoot: string,
  checkout = repositoryRoot,
): {
  identity: string
  entries: string[][]
  ignore: IgnoreStamp | null | undefined
} | null {
  if (!statSync(path, { throwIfNoEntry: false })?.isDirectory()) return null
  if (isInertDependencyRoot(path)) return null
  const dependencyRoot = basename(path) === 'node_modules'
  const siblings = readdirSync(path, { withFileTypes: true })
  const sourceStem = (name: string) =>
    parse(name)
      .name.normalize('NFC')
      .toLowerCase()
      .replace(/\.(?:ios|android|native|web)$/, '')
  // a workspace package reached through its node_modules link is the same
  // directory as the package itself, so it takes the package's inventory rules.
  const realPath = realpathSync.native(path)
  const repositoryPath = relative(cachedRealPath(checkout), realPath)
  const portable = !(
    repositoryPath.split('/').includes('node_modules') ||
    isAbsolute(repositoryPath) ||
    repositoryPath === '..' ||
    repositoryPath.startsWith('../')
  )
  // a workspace package's build outputs leave its inventory wherever it is
  // fingerprinted: another package's build records it as a resolution
  // directory while that package's own build writes its outputs concurrently.
  const root =
    path === packageRoot ||
    path === checkout ||
    (portable &&
      siblings.some((entry) => entry.isFile() && entry.name === 'package.json'))
  // only known generated outputs can leave portable source inventory.
  const candidates = portable
    ? siblings
        .filter(
          (entry) =>
            (root &&
              ((entry.isFile() &&
                ((entry.name.startsWith('.tmp-') && entry.name.endsWith('.lock')) ||
                  /^\.[0-9a-f]+-[0-9a-f]+\.bun-build$/.test(entry.name))) ||
                // gitignored dotenv files/links vary between CI runners and lander workspaces;
                // builds that read them record each env file explicitly as a content input.
                ((entry.isFile() || entry.isSymbolicLink()) &&
                  /^\.env(?:\..+)?$/.test(entry.name)))) ||
            (entry.isDirectory() && entry.name === '__pycache__') ||
            (repositoryPath === 'packages/peach-engine' &&
              entry.isFile() &&
              /^\.native-artifacts(?:(?:-worker-(?:graphite|headless))?(?:\.\d+)?|\.install\.lock)$/.test(
                entry.name,
              )) ||
            // the CLI and site materialize proof outputs alongside tracked inputs.
            // the files actually imported are fingerprinted by content.
            (repositoryPath === 'packages/peach-compat/src/generated' &&
              (entry.isFile() || entry.isDirectory())) ||
            // content-named cli companions accumulate differently per checkout;
            // the one a build loads is recorded as an input by content.
            (repositoryPath === 'public/sootsim/node' &&
              entry.isFile() &&
              /^cli-[a-f0-9]{64}\.cjs$/.test(entry.name)) ||
            // the cli build writes these identities into the package root that
            // its node runtime build records as a resolution directory.
            (repositoryPath === 'packages/peachsim' &&
              entry.isFile() &&
              /^(?:runtime-companion|node-runtime)\.json(?:\.\d+\.tmp)?$/.test(
                entry.name,
              )) ||
            (repositoryPath === 'public' &&
              ((entry.isDirectory() &&
                (entry.name === 'deps-native' ||
                  entry.name === 'deps-web' ||
                  entry.name === 'editor-types')) ||
                (entry.isFile() &&
                  (entry.name === 'sw.js' ||
                    entry.name === 'sootsim-runtime.js' ||
                    entry.name === 'editor-types.json')))),
        )
        .map((entry) => join(repositoryPath, entry.name))
    : []
  // check-ignore consults the index by default, including tracked descendants of directories.
  const inert = new Set<string>()
  let ignore: IgnoreStamp | null | undefined
  if (candidates.length) {
    const rules = ['.gitignore']
    for (let dir = repositoryPath; dir && dir !== '.'; dir = dirname(dir))
      rules.push(join(dir, '.gitignore'))
    const inputs = ignoreInputs(checkout, rules)
    const ignored = spawnSync('git', ['check-ignore', '-v', '-z', '--stdin'], {
      cwd: checkout,
      encoding: 'utf8',
      input: candidates.join('\0'),
    })
    if (ignored.error || (ignored.status !== 0 && ignored.status !== 1))
      throw (
        ignored.error ?? new Error(`cannot inspect build ignore rules: ${repositoryPath}`)
      )
    // verbose -z reports source, line, pattern and path, including negations.
    // only repo matches are decided by the index and ancestor .gitignore files.
    const fields = ignored.stdout.split('\0')
    let local = true
    for (let i = 0; i < fields.length - 1; i += 4) {
      if (!rules.includes(fields[i]!)) local = false
      if (!fields[i + 2]!.startsWith('!')) inert.add(fields[i + 3]!)
    }
    const unmatched = candidates.filter((candidate) => !inert.has(candidate))
    const determined =
      local &&
      (unmatched.length === 0 ||
        spawnSync(
          'git',
          ['--literal-pathspecs', 'ls-files', '--error-unmatch', '--', ...unmatched],
          { cwd: checkout, stdio: 'ignore' },
        ).status === 0)
    ignore = determined ? { rules, inputs } : null
  }
  const entries = siblings
    .filter((entry) => !root || !isGeneratedRootEntry(entry))
    .filter(
      (entry) =>
        !inert.has(join(repositoryPath, entry.name)) ||
        // generated peers and build locks are not competing source. tracked,
        // unignored and unknown siblings still preserve shadowing changes.
        siblings.some(
          (sibling) =>
            sibling.name !== entry.name &&
            sourceStem(sibling.name) === sourceStem(entry.name) &&
            !inert.has(join(repositoryPath, sibling.name)),
        ),
    )
    // a bare specifier never starts with a dot, so dot entries in node_modules
    // (.bin, .vite-temp, one's startup lock and patch stats) are tool state that
    // concurrent builds write without changing module resolution.
    .filter((entry) => !dependencyRoot || !entry.name.startsWith('.'))
    // a generator's atomic write (`<file>.<uuid|pid>.tmp` or `<file>.tmp-<pid>...`,
    // then rename) runs beside builds in the same tree; resolution never reaches that sibling.
    .filter(
      (entry) =>
        !(
          entry.isFile() &&
          (/\.(?:[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}|\d+)\.tmp$/.test(
            entry.name,
          ) ||
            /\.tmp-(?:inject-)?\d+(?:-[0-9a-f-]+)*$/i.test(entry.name))
        ),
    )
    .filter(
      (entry) => !(entry.isDirectory() && isInertDependencyRoot(join(path, entry.name))),
    )
    .map((entry) => [
      entry.name,
      entry.isDirectory() ? 'directory' : entry.isSymbolicLink() ? 'link' : 'file',
    ])
    .sort(([a], [b]) => keyCollator.compare(a!, b!))
  // portable stamps name the same directory relative to their canonical source root.
  const identity = relative(cachedRealPath(identityRoot), realPath)
  return { identity, entries, ignore }
}

export function libraryCompilerOverride(): string | null {
  return process.env.ESBUILD_BINARY_PATH ? resolve(process.env.ESBUILD_BINARY_PATH) : null
}

export function libraryCompilerInputs(packageRoot: string): [string, string, string] {
  const require = createRequire(join(packageRoot, 'scripts/build-cli.ts'))
  const entry = require.resolve('esbuild')
  const compilerRequire = createRequire(entry)
  return [
    entry,
    require.resolve('esbuild/package.json'),
    libraryCompilerOverride() ??
      compilerRequire.resolve(
        `@esbuild/${process.platform}-${process.arch}/${process.platform === 'win32' ? 'esbuild.exe' : 'bin/esbuild'}`,
      ),
  ]
}

// packages the library bundles whole. any other it names must be a listed entry or a dependency
export const INLINED_LIBRARY_PACKAGES = new Set([
  '@fontsource/arimo',
  '@jridgewell/gen-mapping',
  '@jridgewell/trace-mapping',
  '@one/bundler',
  '@one/route-manifest',
  '@one/runtime',
  '@peach/compat',
  '@resvg/resvg-wasm',
  'fflate',
  'pixelmatch',
  'pngjs',
  'svgpath',
  'tldts',
])

export function libraryResolvedEntries(packageRoot: string): Record<string, string> {
  const require = createRequire(join(packageRoot, 'scripts/build-cli.ts'))
  return Object.fromEntries(
    [
      '@contrast/runtime-delivery',
      '@contrast/runtime-delivery/version',
      '@one/bundler/workspace-root',
      '@one/native-engine/verified-download',
      '@one/runtime/globals/fnv1a',
      '@one/runtime/globals/swift-ui-fields',
      '@one/runtime/web/wasm-memory',
      '@peach/box/plane',
      '@peach/compat/native-package-names',
      ...Object.keys(globalsPackage.exports).map((entry) =>
        entry === '.' ? '@peach/globals' : `@peach/globals${entry.slice(1)}`,
      ),
      'json5',
    ].map((name) => [name, require.resolve(name)]),
  )
}

// bundled, a dynamic import of a CommonJS package carries only `default`; run from
// source, bun fills in the names too, so the missing one shows up only once released.
export function namedCommonJsImports(metafile: Metafile, root = process.cwd()): string[] {
  const refused: string[] = []
  for (const [input, { format, imports }] of Object.entries(metafile.inputs)) {
    if (format !== 'esm') continue
    for (const { path, kind, original } of imports) {
      if (kind !== 'dynamic-import' || !original) continue
      if (metafile.inputs[path]?.format !== 'cjs') continue
      const names = readFileSync(resolve(root, input), 'utf8')
        .split(/await import\(\s*/)
        .flatMap((before, index, parts) =>
          parts[index + 1]?.slice(1).startsWith(`${original}'`)
            ? (/\{([^{}]*)\}\s*=\s*$/.exec(before)?.[1]?.split(',') ?? [])
            : [],
        )
        .map((name) => name.trim())
        .filter((name) => name && !/^default\b/.test(name))
      if (names.length)
        refused.push(
          `${input}: { ${names.join(', ')} } is undefined once bundled; import ${original} statically or read it from .default`,
        )
    }
  }
  return refused
}

export function packageResolutionDirectories(
  from: string,
  specifiers: Iterable<string>,
  checkout?: string,
): Set<string> {
  // record workspace package search locations, independent of runtime-global
  // lookup paths. resolved files and their ancestors are captured separately.
  const lookupPaths: string[] = []
  let directory = dirname(resolve(from))
  while (true) {
    if (basename(directory) !== 'node_modules')
      lookupPaths.push(join(directory, 'node_modules'))
    if (directory === checkout) break
    const parent = dirname(directory)
    if (parent === directory) break
    directory = parent
  }
  const directories = new Set<string>()
  for (const specifier of specifiers) {
    if (specifier.startsWith('.') || specifier.startsWith('/')) {
      const candidate = resolve(dirname(from), specifier)
      directories.add(candidate)
      directories.add(dirname(candidate))
      continue
    }
    const parts = specifier.split('/')
    const packageName = parts.slice(0, specifier.startsWith('@') ? 2 : 1).join('/')
    for (const lookupPath of lookupPaths) {
      const candidate = join(lookupPath, specifier)
      directories.add(join(lookupPath, packageName))
      directories.add(candidate)
      directories.add(dirname(candidate))
    }
  }
  return directories
}

export function libraryLookupDirectories(
  packageRoot: string,
  entries: Iterable<string>,
  compilerEntry: string,
  compilerOverride: string | null,
  checkout = repositoryRoot,
): Set<string> {
  const directories = packageResolutionDirectories(
    join(packageRoot, 'scripts/build-cli.ts'),
    [...entries, 'esbuild'].sort(),
    checkout,
  )
  if (compilerOverride === null) {
    for (const directory of packageResolutionDirectories(
      compilerEntry,
      [`@esbuild/${process.platform}-${process.arch}`],
      checkout,
    ))
      directories.add(directory)
  }
  return directories
}

// retain digests only. ancestor package/config files and absent files protect
// selection; directory names protect extension and directory-index resolution.
// beside the conformance fixture tenant output: every file its build consumed, by content.
export const CONFORMANCE_FIXTURE_RECORD = 'peach-build-inputs-conformance-fixtures.json'
export const CONFORMANCE_FIXTURE_RECORDS = {
  core: 'peach-build-inputs-core-fixtures.json',
  expokotlin: 'peach-build-inputs-expokotlin-fixtures.json',
  library: CONFORMANCE_FIXTURE_RECORD,
  navigation: 'peach-build-inputs-navigation-fixtures.json',
  skia: 'peach-build-inputs-skia-fixtures.json',
  webview: 'peach-build-inputs-webview-fixtures.json',
} as const
export type ConformanceFixtureBundle = keyof typeof CONFORMANCE_FIXTURE_RECORDS

export type SharedBuildInputCapture = {
  files: Map<string, string | null>
  directories: Set<string>
  ancestors: Set<string>
}

export function captureResolutionInputs(
  directory: string,
  packageRoot: string,
  snapshot: ProducerBuildInputs,
  identityRoot?: string,
  shared?: SharedBuildInputCapture,
) {
  directory = resolve(directory)
  if (directory in snapshot.directories || shared?.directories.has(directory)) return
  const checkout = identityRoot ? resolve(identityRoot) : repositoryRoot
  const candidate = statSync(directory, { throwIfNoEntry: false })
  if (candidate?.isFile()) {
    if (!(directory in snapshot.inputs) && !shared?.files.has(directory)) {
      const hash = fileHash(directory)
      snapshot.inputs[directory] = hash
      shared?.files.set(directory, hash)
    }
    directory = dirname(directory)
  } else {
    const digest = candidate?.isDirectory()
      ? directoryHash(directory, packageRoot, identityRoot)
      : null
    snapshot.directories[directory] = digest
    shared?.directories.add(directory)
    if (digest === null) {
      // a non-directory lookup can become either a file or a directory.
      if (!(directory in snapshot.inputs) && !shared?.files.has(directory)) {
        snapshot.inputs[directory] = null
        shared?.files.set(directory, null)
      }
      directory = dirname(directory)
    }
  }
  const visitedAncestors: string[] = []
  while (true) {
    if (shared?.ancestors.has(directory)) break
    if (
      join(directory, 'package.json') in snapshot.inputs &&
      join(directory, 'tsconfig.json') in snapshot.inputs
    )
      break
    visitedAncestors.push(directory)
    for (const name of ['package.json', 'tsconfig.json']) {
      const path = join(directory, name)
      if (!(path in snapshot.inputs) && !shared?.files.has(path)) {
        const hash = fileHash(path)
        snapshot.inputs[path] = hash
        shared?.files.set(path, hash)
      }
    }
    if (
      directory === checkout &&
      (snapshot.inputs[join(directory, 'package.json')] ??
        shared?.files.get(join(directory, 'package.json'))) &&
      (snapshot.inputs[join(directory, 'tsconfig.json')] ??
        shared?.files.get(join(directory, 'tsconfig.json')))
    )
      break
    const parent = dirname(directory)
    if (parent === directory) break
    directory = parent
  }
  if (shared) {
    for (const dir of visitedAncestors) shared.ancestors.add(dir)
  }
}

// the producer supplies the selected path. do not reinterpret aliases or scan
// source that the bundler did not reach.
export function captureBuildResolution(
  entry: BuildInputResolution,
  root: string,
  snapshot: ProducerBuildInputs,
  shared?: SharedBuildInputCapture,
): void {
  if (
    entry.resolved !== null &&
    isAbsolute(entry.resolved) &&
    !entry.resolved.includes('\0')
  ) {
    if (!(entry.resolved in snapshot.inputs) && !shared?.files.has(entry.resolved)) {
      const hash = fileHash(entry.resolved)
      snapshot.inputs[entry.resolved] = hash
      shared?.files.set(entry.resolved, hash)
    }
    captureResolutionInputs(
      dirname(entry.resolved),
      root,
      snapshot,
      repositoryRoot,
      shared,
    )
  }
  if (
    entry.importer !== null &&
    isAbsolute(entry.importer) &&
    !entry.importer.includes('\0') &&
    !entry.specifier.includes('\0')
  ) {
    // the fixture's metro file map ends at the checkout even for missing optional imports.
    const bounded =
      entry.resolved === null
        ? entry.phase === 'metro'
        : !isAbsolute(entry.resolved) ||
          entry.resolved.startsWith(`${repositoryRoot}${sep}`)
    for (const directory of packageResolutionDirectories(
      entry.importer,
      [
        entry.specifier.startsWith('file:') && entry.resolved !== null
          ? entry.resolved
          : entry.specifier,
      ],
      bounded ? repositoryRoot : undefined,
    ))
      captureResolutionInputs(directory, root, snapshot, repositoryRoot, shared)
  }
  const resolutions = (snapshot.resolutions ??= [])
  resolutions.push(entry)
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function sortRecordKeys(value: unknown): unknown {
  if (Array.isArray(value)) return value.map(sortRecordKeys)
  if (isRecord(value)) {
    const sorted: Record<string, unknown> = {}
    for (const key of Object.keys(value).sort()) {
      sorted[key] = sortRecordKeys(value[key])
    }
    return sorted
  }
  return value
}

// parallel producers discover the same inputs in different orders.
export function stringifyBuildInputs(record: unknown): string {
  return JSON.stringify(sortRecordKeys(record), null, 2)
}

export function isLibraryInputsRecord(value: unknown): value is LibraryInputsRecord {
  if (
    !isRecord(value) ||
    value.version !== 2 ||
    typeof value.compilerPlatform !== 'string' ||
    typeof value.environmentDigest !== 'string' ||
    !/^[a-f0-9]{64}$/.test(value.environmentDigest)
  )
    return false
  if (
    !Array.isArray(value.lookupDirectories) ||
    value.lookupDirectories.length === 0 ||
    !value.lookupDirectories.every((path) => typeof path === 'string' && path.length > 0)
  )
    return false
  if (value.compilerOverride !== null && typeof value.compilerOverride !== 'string')
    return false
  for (const field of ['inputs', 'directories', 'outputs', 'entries']) {
    const entries = value[field]
    if (!isRecord(entries) || Object.keys(entries).length === 0) return false
    for (const [path, hash] of Object.entries(entries)) {
      if (
        !path ||
        (field === 'entries'
          ? typeof hash !== 'string' || !hash
          : hash !== null && (typeof hash !== 'string' || !/^[a-f0-9]{64}$/.test(hash)))
      )
        return false
      if (field === 'outputs' && hash === null) return false
    }
  }
  return (
    Array.isArray(value.compiler) &&
    value.compiler.length === 3 &&
    value.compiler.every((path) => typeof path === 'string' && path.length > 0)
  )
}

// the refusal keeps what a later reader cannot recover: both digests, a second
// read that separates a torn read from a stable change, and the file's own
// timestamps. digests and metadata only, never contents; the writer stays unknown.
export function describeDigestMismatch(
  path: string,
  expected: string | null,
  observed: string | null,
  read: (path: string) => string | null = fileHash,
): string {
  const digest = (value: string | null) => value ?? 'absent'
  // a supplemental read that throws must not replace the digests already known
  const supplemental = <T>(run: () => T): T | 'unavailable' => {
    try {
      return run()
    } catch {
      return 'unavailable'
    }
  }
  const reread = supplemental(() => read(path))
  const stat = supplemental(() => statSync(path, { throwIfNoEntry: false }))
  const metadata =
    stat === 'unavailable'
      ? 'stat=unavailable'
      : stat
        ? `size=${stat.size} mtime=${stat.mtime.toISOString()} ctime=${stat.ctime.toISOString()} ino=${stat.ino}`
        : 'stat=absent'
  const rereadText =
    reread === 'unavailable'
      ? 'reread=unavailable'
      : `reread=${digest(reread)} ${reread === observed ? 'stable' : 'unstable'}`
  return `expected=${digest(expected)} observed=${digest(observed)} ${rereadText} ${metadata}`
}

// the stamp keeps only a hash, so the refusal names the most recently touched entries,
// which is where a mid-build creation shows.
function newestEntries(path: string, packageRoot: string, identityRoot?: string): string {
  const names =
    directoryInventory(path, packageRoot, identityRoot ?? packageRoot)?.entries ?? []
  return names
    .map(
      ([name]) =>
        [
          name,
          lstatSync(join(path, name!), { throwIfNoEntry: false })?.mtimeMs ?? 0,
        ] as const,
    )
    .sort((a, b) => b[1] - a[1])
    .slice(0, 5)
    .map(([name, mtime]) => `${name}@${new Date(mtime).toISOString()}`)
    .join(', ')
}

export function requireBuildInputsCurrent(
  snapshot: ProducerBuildInputs,
  packageRoot: string,
  identityRoot?: string,
): void {
  for (const { command, cwd, resolved, platform, searchPath } of snapshot.commands ??
    []) {
    if (platform !== `${process.platform}-${process.arch}`)
      throw new Error(`build command platform changed: ${command}`)
    const selected = resolveBuildCommand(command, cwd, searchPath)
    if (selected !== resolved)
      throw new Error(
        `build command selection changed: ${command} (recorded ${resolved}, now ${selected})`,
      )
  }
  // source edits decide a rebuild before reading the installed dependency tree.
  const inputs = Object.entries(snapshot.inputs)
  for (const dependencies of [false, true]) {
    for (const [path, hash] of inputs) {
      if (path.includes(`${sep}node_modules${sep}`) !== dependencies) continue
      const observed = fileHash(path)
      if (observed !== hash)
        throw new Error(
          `build input changed: ${path} (${describeDigestMismatch(path, hash, observed)})`,
        )
    }
  }
  for (const [path, hash] of Object.entries(snapshot.directories)) {
    const observed = directoryHash(path, packageRoot, identityRoot)
    if (observed !== hash)
      throw new Error(
        `build resolution directory changed: ${path} (${describeDigestMismatch(path, hash, observed, (directory) => directoryHash(directory, packageRoot, identityRoot))}); newest entries: ${newestEntries(path, packageRoot, identityRoot)}`,
      )
  }
}

export async function requireBuildInputsCurrentAsync(
  snapshot: ProducerBuildInputs,
  packageRoot: string,
  identityRoot?: string,
): Promise<void> {
  for (const { command, cwd, resolved, platform, searchPath } of snapshot.commands ??
    []) {
    if (platform !== `${process.platform}-${process.arch}`)
      throw new Error(`build command platform changed: ${command}`)
    const selected = resolveBuildCommand(command, cwd, searchPath)
    if (selected !== resolved)
      throw new Error(
        `build command selection changed: ${command} (recorded ${resolved}, now ${selected})`,
      )
  }
  // source edits decide a rebuild before reading the installed dependency tree.
  const entries = Object.entries(snapshot.inputs)
  for (const dependencies of [false, true]) {
    const pending = entries.filter(
      ([path]) => path.includes(`${sep}node_modules${sep}`) === dependencies,
    )
    let index = 0
    await Promise.all(
      Array.from({ length: Math.min(64, pending.length) }, async () => {
        while (index < pending.length) {
          const [path, hash] = pending[index++]!
          const observed = await fileHashAsync(path)
          if (observed !== hash)
            throw new Error(
              `build input changed: ${path} (${describeDigestMismatch(path, hash, observed)})`,
            )
        }
      }),
    )
  }
  for (const [path, hash] of Object.entries(snapshot.directories)) {
    const observed = directoryHash(path, packageRoot, identityRoot)
    if (observed !== hash)
      throw new Error(
        `build resolution directory changed: ${path} (${describeDigestMismatch(path, hash, observed, (directory) => directoryHash(directory, packageRoot, identityRoot))}); newest entries: ${newestEntries(path, packageRoot, identityRoot)}`,
      )
  }
}

// the record a producer leaves beside its outputs: every consumed file and
// resolution directory by content, portable across checkouts of the repository.
export function viteBuildInputsRecord(
  root: string,
  snapshot: ProducerBuildInputs,
  identityRoot: string = repositoryRoot,
) {
  const path = (value: string) => {
    if (!isAbsolute(value) || value.includes('\0')) return value
    const local = relative(identityRoot, value)
    return local === '..' || local.startsWith(`..${sep}`) || isAbsolute(local)
      ? value
      : local || '.'
  }
  const portable = (entries: Record<string, string | null>) =>
    Object.fromEntries(Object.entries(entries).map(([file, hash]) => [path(file), hash]))
  const resolutions = snapshot.resolutions?.map((entry) => ({
    phase: entry.phase,
    platform: entry.platform,
    conditions: entry.conditions,
    importer: entry.importer === null ? null : path(entry.importer),
    importerIsFile:
      entry.importer !== null &&
      isAbsolute(entry.importer) &&
      !entry.importer.includes('\0'),
    specifierKind: entry.specifier.startsWith('file:')
      ? 'url'
      : isAbsolute(entry.specifier)
        ? 'path'
        : 'bare',
    specifier: entry.specifier.startsWith('file:')
      ? path(fileURLToPath(entry.specifier))
      : path(entry.specifier),
    specifierSuffix: entry.specifier.startsWith('file:')
      ? new URL(entry.specifier).search + new URL(entry.specifier).hash
      : '',
    resolved: entry.resolved === null ? null : path(entry.resolved),
    resolvedIsFile:
      entry.resolved !== null &&
      isAbsolute(entry.resolved) &&
      !entry.resolved.includes('\0'),
  }))
  return {
    version: 1,
    root: relative(identityRoot, root),
    inputs: portable(snapshot.inputs),
    directories: portable(snapshot.directories),
    proofResolutions: captureProofResolutionDirectories(identityRoot, [
      ...Object.keys(snapshot.inputs),
      ...Object.keys(snapshot.directories),
    ]),
    proofGlobRoots: captureProofGlobRoots(identityRoot, root, snapshot.inputs),
    resolutions:
      resolutions &&
      [...new Map(resolutions.map((entry) => [JSON.stringify(entry), entry]))]
        .sort(([a], [b]) => keyCollator.compare(a, b))
        .map(([, entry]) => entry),
    commands: snapshot.commands
      ?.map((entry) => ({
        command: entry.command,
        platform: entry.platform,
        cwd: path(entry.cwd),
        resolved: path(entry.resolved),
        searchPath: entry.searchPath
          ?.split(delimiter)
          .map((directory) => path(resolve(entry.cwd, directory)))
          .join(delimiter),
      }))
      .sort((a, b) => JSON.stringify(a).localeCompare(JSON.stringify(b))),
  }
}

export function writeViteBuildInputs(
  recordPath: string,
  root: string,
  snapshot: ProducerBuildInputs,
  identityRoot: string = repositoryRoot,
): void {
  mkdirSync(dirname(recordPath), { recursive: true })
  // a watcher stopped mid-write must not leave a partial record for the next start
  const partial = `${recordPath}.${process.pid}.tmp`
  writeFileSync(
    partial,
    `${stringifyBuildInputs(viteBuildInputsRecord(root, snapshot, identityRoot))}\n`,
  )
  renameSync(partial, recordPath)
}

export function readViteBuildInputs(
  outDir: string,
  recordName = 'peach-build-inputs.json',
): { root: string } & ProducerBuildInputs {
  const path = join(outDir, '.vite', recordName)
  const record: unknown = JSON.parse(readFileSync(path, 'utf8'))
  return parseViteBuildInputs(record, path)
}

export function parseViteBuildInputs(
  record: unknown,
  path: string,
): { root: string } & ProducerBuildInputs {
  if (
    !isRecord(record) ||
    record.version !== 1 ||
    typeof record.root !== 'string' ||
    isAbsolute(record.root) ||
    !isRecord(record.inputs) ||
    !isRecord(record.directories) ||
    Object.keys(record.inputs).length === 0
  )
    throw new Error(`invalid Vite build inputs: ${path}`)
  const inputs: Record<string, string | null> = {}
  const directories: Record<string, string | null> = {}
  for (const [entries, destination] of [
    [record.inputs, inputs],
    [record.directories, directories],
  ] satisfies [Record<string, unknown>, Record<string, string | null>][]) {
    for (const [input, hash] of Object.entries(entries)) {
      if (
        !input ||
        (hash !== null && (typeof hash !== 'string' || !/^[a-f0-9]{64}$/.test(hash)))
      )
        throw new Error(`invalid Vite build input digest: ${input}`)
      destination[resolve(repositoryRoot, input)] = hash
    }
  }
  const resolutions: BuildInputResolution[] = []
  if (record.resolutions !== undefined) {
    if (!Array.isArray(record.resolutions))
      throw new Error(`invalid build resolutions: ${path}`)
    for (const entry of record.resolutions) {
      if (
        !isRecord(entry) ||
        (entry.importer !== null && typeof entry.importer !== 'string') ||
        typeof entry.importerIsFile !== 'boolean' ||
        typeof entry.resolvedIsFile !== 'boolean' ||
        typeof entry.specifier !== 'string' ||
        typeof entry.specifierSuffix !== 'string' ||
        (entry.resolved !== null && typeof entry.resolved !== 'string') ||
        typeof entry.platform !== 'string' ||
        !Array.isArray(entry.conditions) ||
        !entry.conditions.every((condition) => typeof condition === 'string')
      )
        throw new Error(`invalid build resolution: ${path}`)
      const phase = entry.phase
      if (phase !== 'node' && phase !== 'vite' && phase !== 'metro' && phase !== 'jest')
        throw new Error(`invalid build resolution phase: ${path}`)
      const specifierKind = entry.specifierKind
      if (specifierKind !== 'url' && specifierKind !== 'path' && specifierKind !== 'bare')
        throw new Error(`invalid build resolution specifier: ${path}`)
      resolutions.push({
        phase,
        importer:
          entry.importer === null
            ? null
            : entry.importerIsFile
              ? resolve(repositoryRoot, entry.importer)
              : entry.importer,
        specifier:
          specifierKind === 'url'
            ? pathToFileURL(resolve(repositoryRoot, entry.specifier)).href +
              entry.specifierSuffix
            : specifierKind === 'path'
              ? resolve(repositoryRoot, entry.specifier)
              : entry.specifier,
        resolved:
          entry.resolved === null
            ? null
            : entry.resolvedIsFile
              ? resolve(repositoryRoot, entry.resolved)
              : entry.resolved,
        platform: entry.platform,
        conditions: entry.conditions,
      })
    }
  }
  const commands: BuildInputCommand[] = []
  if (record.commands !== undefined) {
    if (!Array.isArray(record.commands))
      throw new Error(`invalid build commands: ${path}`)
    for (const entry of record.commands) {
      if (
        !isRecord(entry) ||
        typeof entry.command !== 'string' ||
        typeof entry.cwd !== 'string' ||
        typeof entry.resolved !== 'string' ||
        typeof entry.platform !== 'string' ||
        (entry.searchPath !== undefined && typeof entry.searchPath !== 'string')
      )
        throw new Error(`invalid build command: ${path}`)
      if (typeof inputs[resolve(repositoryRoot, entry.resolved)] !== 'string')
        throw new Error(`build command has no executable digest: ${path}`)
      commands.push({
        command: entry.command,
        cwd: resolve(repositoryRoot, entry.cwd),
        resolved: resolve(repositoryRoot, entry.resolved),
        platform: entry.platform,
        searchPath: entry.searchPath
          ?.split(delimiter)
          .map((directory) => resolve(repositoryRoot, directory))
          .join(delimiter),
      })
    }
  }
  return {
    root: resolve(repositoryRoot, record.root),
    inputs,
    directories,
    resolutions,
    commands,
  }
}

export type BuildInputsScanCache = {
  files: Map<string, string | null>
  dirs: Map<string, string | null>
  commands: Map<string, string | null>
  hotInputs: Set<string>
  hotDirs: Set<string>
}

export function createBuildInputsScanCache(): BuildInputsScanCache {
  return {
    files: new Map(),
    dirs: new Map(),
    commands: new Map(),
    hotInputs: new Set(),
    hotDirs: new Set(),
  }
}

export function isViteBuildInputsCurrent(
  outDir: string,
  recordName = 'peach-build-inputs.json',
  scanCache?: BuildInputsScanCache,
): boolean {
  const path = join(outDir, '.vite', recordName)
  let raw: unknown
  try {
    raw = JSON.parse(readFileSync(path, 'utf8'))
  } catch {
    return false
  }
  if (!isRecord(raw) || !isRecord(raw.inputs) || !isRecord(raw.directories)) return false
  if (scanCache) {
    for (const rel of scanCache.hotInputs) {
      if (!Object.hasOwn(raw.inputs, rel)) continue
      const expected = raw.inputs[rel]
      const abs = resolve(repositoryRoot, rel)
      const observed = scanCache.files.get(abs)
      if (observed !== undefined && observed !== expected) return false
    }
    if (typeof raw.root === 'string' && !isAbsolute(raw.root)) {
      const packageRoot = resolve(repositoryRoot, raw.root)
      for (const rel of scanCache.hotDirs) {
        if (!Object.hasOwn(raw.directories, rel)) continue
        const expected = raw.directories[rel]
        const abs = resolve(repositoryRoot, rel)
        const key = `${packageRoot}\0${abs}`
        const observed = scanCache.dirs.get(key)
        if (observed !== undefined && observed !== expected) return false
      }
    }
  }
  let record: { root: string } & ProducerBuildInputs
  try {
    record = parseViteBuildInputs(raw, path)
  } catch {
    return false
  }
  const platformKey = `${process.platform}-${process.arch}`
  for (const { command, cwd, resolved, platform, searchPath } of record.commands ?? []) {
    if (platform !== platformKey) return false
    const cmdKey = `${command}\0${cwd}\0${searchPath ?? ''}`
    let selected = scanCache?.commands.get(cmdKey)
    if (selected === undefined) {
      selected = resolveBuildCommand(command, cwd, searchPath)
      scanCache?.commands.set(cmdKey, selected)
    }
    if (selected !== resolved) return false
  }
  const portableKey = (abs: string) => {
    const local = relative(repositoryRoot, abs)
    return local === '..' || local.startsWith(`..${sep}`) || isAbsolute(local)
      ? abs
      : local || '.'
  }
  const inputs = Object.entries(record.inputs)
  for (const dependencies of [false, true]) {
    for (const [abs, hash] of inputs) {
      if (abs.includes(`${sep}node_modules${sep}`) !== dependencies) continue
      let observed = scanCache?.files.get(abs)
      if (observed === undefined) {
        observed = fileHash(abs)
        scanCache?.files.set(abs, observed)
      }
      if (observed !== hash) {
        scanCache?.hotInputs.add(portableKey(abs))
        return false
      }
    }
  }
  for (const [abs, hash] of Object.entries(record.directories)) {
    const key = `${record.root}\0${abs}`
    let observed = scanCache?.dirs.get(key)
    if (observed === undefined) {
      observed = directoryHash(abs, record.root, repositoryRoot)
      scanCache?.dirs.set(key, observed)
    }
    if (observed !== hash) {
      scanCache?.hotDirs.add(portableKey(abs))
      return false
    }
  }
  return true
}

export function requireViteBuildInputs(
  outDir: string,
  recordName = 'peach-build-inputs.json',
): void {
  const record = readViteBuildInputs(outDir, recordName)
  requireBuildInputsCurrent(record, record.root, repositoryRoot)
}

// the files a project's own jest loads. they bundle without the compiler's embedded assets.
export const JEST_DRIVER_ENTRIES = [
  'index.ts',
  'jest-preset.cjs',
  'jest-config.cjs',
  'jest-environment.cjs',
  'jest-setup-after-env.cjs',
  'jest-transform.cjs',
]

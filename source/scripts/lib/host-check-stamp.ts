import { spawnSync } from 'node:child_process'
import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { availableParallelism, homedir } from 'node:os'
import { dirname, isAbsolute, join, relative, resolve } from 'node:path'
import { fileHash } from '../../packages/peachsim/scripts/library-inputs.ts'
import { isRecord } from '../../src/helpers/objectGuards.ts'

const FORMAT_VERSION = 4
const MAX_ENTRIES = 8

// root and workspace resolver manifests plus dependency pins that can redirect
// module resolution (package.json exports/imports/main/types, tsconfig paths,
// bunfig preloads, patches) without modifying any previously loaded source file
// or changing directory listings.
const BASE_SCOPE_PATHS = [
  'package.json',
  ':(glob)**/package.json',
  'tsconfig.json',
  ':(glob)**/tsconfig*.json',
  'bun.lock',
  'bunfig.toml',
  'patches',
  'scripts/lib/host-check-stamp.ts',
  'scripts/lib/record-loaded-modules.ts',
] as const

export interface HostCheckGitBatch {
  readonly repoRoot: string
  /** End the shared scan after running work that may mutate files. */
  invalidate: () => void
}

type GitBatchState = {
  repoRoot: string
  diffPositiveSet: ReadonlySet<string>
  diffExcludes: readonly string[]
  diffPaths: readonly string[]
  untrackedPositiveSet: ReadonlySet<string>
  untrackedExcludes: readonly string[]
  untrackedPaths: readonly string[]
  lsEntries?: { raw: string; rel: string }[] | null
  trackedList?: string | null
  diffFiles?: string[] | null
  untrackedFiles?: string[] | null
}

const gitBatchStates = new WeakMap<HostCheckGitBatch, GitBatchState>()

type CompiledPathspecFilter = {
  matches: (rel: string) => boolean
  hasWildcardInclude: boolean
}

function hasUnnormalizedPathSegment(pathspec: string): boolean {
  if (pathspec.startsWith('/')) return true
  const parts = pathspec.split('/')
  for (let i = 0; i < parts.length; i++) {
    const seg = parts[i]!
    if (seg === '' || seg === '.' || seg === '..') return true
  }
  return false
}

function compileGitPathspecFilter(
  pathspecs: readonly string[],
): CompiledPathspecFilter | null {
  let matchAll = false
  let incPkgJson = false
  let incTsconfig = false
  const includeExact = new Set<string>()
  const includePrefixes: string[] = []
  const excludeExact = new Set<string>()
  const excludePrefixes: string[] = []
  let hasPositive = false

  for (const raw of pathspecs) {
    if (raw === ':(glob)**/package.json') {
      incPkgJson = true
      hasPositive = true
      continue
    }
    if (raw === ':(glob)**/tsconfig*.json') {
      incTsconfig = true
      hasPositive = true
      continue
    }
    if (raw.startsWith(':(exclude)')) {
      const rest = raw.slice(':(exclude)'.length)
      if (/[:*?[\]\\]/.test(rest)) return null
      const norm = rest.replace(/\/+$/, '')
      if (!norm || norm === '.' || hasUnnormalizedPathSegment(norm)) return null
      excludeExact.add(norm)
      excludePrefixes.push(`${norm}/`)
      continue
    }
    if (raw.startsWith(':') || /[*?[\]\\]/.test(raw)) return null
    hasPositive = true
    if (raw === '.') {
      matchAll = true
      continue
    }
    const norm = raw.replace(/\/+$/, '')
    if (!norm || hasUnnormalizedPathSegment(norm)) return null
    includeExact.add(norm)
    includePrefixes.push(`${norm}/`)
  }

  const matches = (rel: string): boolean => {
    if (excludeExact.size > 0) {
      if (excludeExact.has(rel)) return false
      for (let i = 0; i < excludePrefixes.length; i++) {
        if (rel.startsWith(excludePrefixes[i]!)) return false
      }
    }
    if (matchAll || !hasPositive) return true
    if (incPkgJson && (rel === 'package.json' || rel.endsWith('/package.json')))
      return true
    if (incTsconfig) {
      const slash = rel.lastIndexOf('/')
      const base = slash >= 0 ? rel.slice(slash + 1) : rel
      if (base.startsWith('tsconfig') && base.endsWith('.json')) return true
    }
    if (includeExact.has(rel)) return true
    for (let i = 0; i < includePrefixes.length; i++) {
      if (rel.startsWith(includePrefixes[i]!)) return true
    }
    return false
  }
  return { matches, hasWildcardInclude: incPkgJson || incTsconfig }
}

function splitPositiveAndExcludes(pathspecs: readonly string[]): {
  positives: Set<string>
  excludes: string[]
} | null {
  const positives = new Set<string>()
  const excludes: string[] = []
  for (const spec of pathspecs) {
    if (spec.startsWith(':(exclude)')) {
      const rest = spec.slice(':(exclude)'.length)
      if (/[:*?[\]\\]/.test(rest)) return null
      const norm = rest.replace(/\/+$/, '')
      if (!norm || norm === '.' || hasUnnormalizedPathSegment(norm)) return null
      excludes.push(norm)
    } else {
      positives.add(spec)
    }
  }
  return { positives, excludes }
}

function batchCoversTarget(
  batchPositives: ReadonlySet<string>,
  batchExcludes: readonly string[],
  targetPaths: readonly string[],
  targetFilter: CompiledPathspecFilter,
): boolean {
  for (const spec of targetPaths) {
    if (!spec.startsWith(':(exclude)') && !batchPositives.has(spec)) return false
  }
  if (batchExcludes.length > 0) {
    if (targetFilter.hasWildcardInclude) return false
    for (const excl of batchExcludes) {
      if (targetFilter.matches(excl) || targetFilter.matches(`${excl}/__probe__`))
        return false
      const exclPrefix = `${excl}/`
      for (const spec of targetPaths) {
        if (spec.startsWith(':(exclude)')) continue
        const norm = spec.replace(/\/+$/, '')
        if (norm === excl || norm.startsWith(exclPrefix)) return false
      }
    }
  }
  return true
}

/**
 * Share read-only git index, diff-files, and untracked scans across multiple
 * host-stamped checks in one process. Call `invalidate()` after any check miss
 * whose body may mutate working-tree files.
 */
export function createHostCheckGitBatch(
  repoRoot: string,
  scopePaths: readonly string[],
  untrackedScopePaths?: readonly string[],
): HostCheckGitBatch {
  const diffPaths = [...new Set([...BASE_SCOPE_PATHS, ...scopePaths])]
  const diffSplit = splitPositiveAndExcludes(diffPaths)
  const untrackedPaths = [...new Set(untrackedScopePaths ?? [])]
  const untrackedSplit = splitPositiveAndExcludes(untrackedPaths)
  const state: GitBatchState = {
    repoRoot,
    diffPositiveSet: diffSplit?.positives ?? new Set(),
    diffExcludes: diffSplit?.excludes ?? [],
    diffPaths: diffSplit ? diffPaths : [],
    untrackedPositiveSet: untrackedSplit?.positives ?? new Set(),
    untrackedExcludes: untrackedSplit?.excludes ?? [],
    untrackedPaths: untrackedSplit ? untrackedPaths : [],
  }
  const batch: HostCheckGitBatch = {
    repoRoot,
    invalidate() {
      // a cold run would rescan the union of all scopes for every stamp it writes.
      gitBatchStates.delete(batch)
    },
  }
  gitBatchStates.set(batch, state)
  return batch
}

export type RecordedHostCheckOptions = {
  /** Cache directory under ~/.cache/contrast-tasks/ (must carry a v2+ name). */
  cacheName: string
  /** Repository root path. */
  repoRoot: string
  /** Semantic salt for CLI flags, env overrides, or mode toggles. */
  salt?: string
  /** Exact directory/pathspec scopes the check scans (git ls-files / dir walk). */
  scanPaths?: readonly string[]
  /** Whether untracked non-ignored files under scanPaths affect the check. Defaults to true. */
  includeUntracked?: boolean
  /** Narrow pathspecs for untracked scanning when narrower than scanPaths. */
  untrackedPaths?: readonly string[]
  /** Include the sorted repo tracked file-name list (for checks calling tracked.has()). */
  includeTrackedFileList?: boolean
  /** Skip cache when staged index differs from HEAD/worktree (for dual index+worktree checks). */
  requireCleanIndex?: boolean
  /** Optional shared git scan batch for processes running multiple stamped checks. */
  gitBatch?: HostCheckGitBatch
}

export type RecordedHostCheckInput = {
  /** Repo-relative or absolute paths actually loaded/read/bundled during the run. */
  files: Iterable<string>
  /** repo-relative imports from collectEntryClosureFiles for a check hosted in a larger process. */
  entryClosure?: readonly string[]
  /** Repo-relative or absolute paths probed and observed absent during the run. */
  absent?: Iterable<string>
  /** Extra directories whose entry listing must remain identical on hit. */
  dirs?: Iterable<string>
  /** Optional serializable payload returned on cache hit. */
  payload?: unknown
}

type RecordedStampRecord = {
  version: number
  salt: string
  scopeDigest: string
  files: Record<string, string>
  absent: string[]
  dirs: Record<string, string>
  payload?: unknown
}

export function hostCheckCacheDisabled(): boolean {
  return (
    process.argv.includes('--no-cache') || process.env.CONTRAST_NO_CHECK_CACHE === '1'
  )
}

// ephemeral build outputs and scratch directories never participate in module
// resolution or source scans; ignoring them prevents one builder workspace's
// dist-lib/dist-runs/.native-artifacts from busting caches across the host.
const IGNORED_DIR_ENTRIES = new Set([
  '__pycache__',
  '.cache',
  '.native-artifacts',
  '.turbo',
  'coverage',
  'dist',
  'node_modules',
  'playwright-report',
  'test-results',
])

export function isIgnoredDirectoryEntry(
  name: string,
  options?: { keepDistTypes?: boolean },
): boolean {
  if (
    name.endsWith('.tmp') ||
    name.endsWith('.lock') ||
    name.endsWith('.bun-build') ||
    /^\.dist-(?:lib|cli|web)-inputs\.json/.test(name) ||
    name === 'node-runtime.json' ||
    name === 'nitro-superset.lock.json'
  ) {
    return true
  }
  if (name === 'dist-types') return !options?.keepDistTypes
  return name.startsWith('dist-') || IGNORED_DIR_ENTRIES.has(name)
}

export function hashDirectoryEntries(
  absDir: string,
  options?: { keepDistTypes?: boolean },
): string | null {
  let entries: string[]
  try {
    entries = readdirSync(absDir).sort()
  } catch {
    return null
  }
  const hash = createHash('sha256')
  for (const name of entries) {
    // ignore ephemeral temp/lock files and gitignored build output dirs
    if (isIgnoredDirectoryEntry(name, options)) continue
    hash.update(name).update('\0')
  }
  return hash.digest('hex')
}

function normalizeRepoPath(
  realRoot: string,
  candidate: string,
  dirRealpathCache?: Map<string, string>,
): string | null {
  const abs = isAbsolute(candidate) ? candidate : resolve(realRoot, candidate)
  let resolved = abs
  if (dirRealpathCache) {
    const lstat = lstatSync(abs, { throwIfNoEntry: false })
    if (lstat && !lstat.isSymbolicLink()) {
      const parent = dirname(abs)
      let realParent = dirRealpathCache.get(parent)
      if (realParent === undefined) {
        try {
          realParent = realpathSync(parent)
        } catch {
          realParent = parent
        }
        dirRealpathCache.set(parent, realParent)
      }
      resolved = join(
        realParent,
        abs.slice(parent.length + (parent.endsWith('/') ? 0 : 1)),
      )
    } else if (lstat) {
      try {
        resolved = realpathSync(abs)
      } catch {
        resolved = abs
      }
    }
  } else {
    try {
      resolved = realpathSync(abs)
    } catch {
      resolved = abs
    }
  }
  const rel = relative(realRoot, resolved).replaceAll('\\', '/')
  if (!rel || rel.startsWith('../') || isAbsolute(rel)) return null
  return rel
}

function gitStdout(repoRoot: string, args: readonly string[]): string | null {
  const result = spawnSync(
    'git',
    [
      '-c',
      'filter.lfs.process=',
      '-c',
      'filter.lfs.clean=',
      '-c',
      'filter.lfs.smudge=',
      '-c',
      'filter.lfs.required=false',
      ...args,
    ],
    {
      cwd: repoRoot,
      encoding: 'utf8',
      maxBuffer: 64 * 1024 * 1024,
    },
  )
  return result.status === 0 ? result.stdout : null
}

function getBatchLsEntries(state: GitBatchState): { raw: string; rel: string }[] | null {
  if (state.lsEntries !== undefined) return state.lsEntries
  const raw = gitStdout(state.repoRoot, ['ls-files', '-v', '-s', '-z'])
  if (raw === null) {
    state.lsEntries = null
    return null
  }
  const parsed: { raw: string; rel: string }[] = []
  let start = 0
  for (let end = raw.indexOf('\0', start); end !== -1; end = raw.indexOf('\0', start)) {
    if (end > start) {
      const entry = raw.slice(start, end)
      const tab = entry.indexOf('\t')
      if (tab >= 0) parsed.push({ raw: entry, rel: entry.slice(tab + 1) })
    }
    start = end + 1
  }
  state.lsEntries = parsed
  return parsed
}

function computeScopeContext(options: RecordedHostCheckOptions) {
  if (hostCheckCacheDisabled()) return null
  const repoRoot = options.repoRoot
  const batchState =
    options.gitBatch && options.gitBatch.repoRoot === repoRoot
      ? gitBatchStates.get(options.gitBatch)
      : undefined

  const allPaths = [...new Set([...BASE_SCOPE_PATHS, ...(options.scanPaths ?? [])])]
  const scopeFilter = batchState ? compileGitPathspecFilter(allPaths) : null

  let ls: string | null
  if (batchState && scopeFilter) {
    const allLs = getBatchLsEntries(batchState)
    if (allLs === null) return null
    const matched: string[] = []
    for (let i = 0; i < allLs.length; i++) {
      const item = allLs[i]!
      if (scopeFilter.matches(item.rel)) matched.push(item.raw)
    }
    ls = matched.length > 0 ? `${matched.join('\0')}\0` : ''
  } else {
    ls = gitStdout(repoRoot, ['ls-files', '-v', '-s', '-z', '--', ...allPaths])
  }
  if (ls === null) return null

  let diffFiles: string | null
  if (
    batchState &&
    scopeFilter &&
    batchState.diffPaths.length > 0 &&
    batchCoversTarget(
      batchState.diffPositiveSet,
      batchState.diffExcludes,
      allPaths,
      scopeFilter,
    )
  ) {
    if (batchState.diffFiles === undefined) {
      const rawDiff = gitStdout(repoRoot, [
        'diff-files',
        '--no-ext-diff',
        '--no-textconv',
        '--no-renames',
        '--name-only',
        '-z',
        '--',
        ...batchState.diffPaths,
      ])
      batchState.diffFiles = rawDiff === null ? null : rawDiff.split('\0').filter(Boolean)
    }
    if (batchState.diffFiles === null) return null
    const matchedDiff: string[] = []
    for (let i = 0; i < batchState.diffFiles.length; i++) {
      const rel = batchState.diffFiles[i]!
      if (scopeFilter.matches(rel)) matchedDiff.push(rel)
    }
    diffFiles = matchedDiff.length > 0 ? `${matchedDiff.join('\0')}\0` : ''
  } else {
    diffFiles = gitStdout(repoRoot, [
      'diff-files',
      '--no-ext-diff',
      '--no-textconv',
      '--no-renames',
      '--name-only',
      '-z',
      '--',
      ...allPaths,
    ])
  }
  if (diffFiles === null) return null
  const clean = diffFiles.length === 0

  const includeUntracked = options.includeUntracked ?? true
  const untrackedTargets = options.untrackedPaths ?? options.scanPaths ?? []
  let untrackedStdout = ''
  if (includeUntracked && untrackedTargets.length > 0) {
    const untrackedFilter = batchState ? compileGitPathspecFilter(untrackedTargets) : null
    if (
      batchState &&
      untrackedFilter &&
      batchState.untrackedPaths.length > 0 &&
      batchCoversTarget(
        batchState.untrackedPositiveSet,
        batchState.untrackedExcludes,
        untrackedTargets,
        untrackedFilter,
      )
    ) {
      if (batchState.untrackedFiles === undefined) {
        const rawUntracked = gitStdout(repoRoot, [
          'ls-files',
          '--others',
          '--exclude-standard',
          '-z',
          '--',
          ...batchState.untrackedPaths,
        ])
        batchState.untrackedFiles =
          rawUntracked === null ? null : rawUntracked.split('\0').filter(Boolean)
      }
      if (batchState.untrackedFiles === null) return null
      const matchedUntracked: string[] = []
      for (let i = 0; i < batchState.untrackedFiles.length; i++) {
        const rel = batchState.untrackedFiles[i]!
        if (untrackedFilter.matches(rel)) matchedUntracked.push(rel)
      }
      untrackedStdout =
        matchedUntracked.length > 0 ? `${matchedUntracked.join('\0')}\0` : ''
    } else {
      const untracked = gitStdout(repoRoot, [
        'ls-files',
        '--others',
        '--exclude-standard',
        '-z',
        '--',
        ...untrackedTargets,
      ])
      if (untracked === null) return null
      untrackedStdout = untracked
    }
  }

  // dual index+working-tree checks are identical iff index matches worktree
  // across the scanned scope (no worktree diff and no untracked files there),
  // even when GIT_INDEX_FILE is set or HEAD differs from the staged index.
  if (options.requireCleanIndex) {
    if (untrackedStdout.length > 0) return null
    const scanPaths = options.scanPaths ?? []
    const scanClean =
      clean ||
      (scanPaths.length > 0 &&
        gitStdout(repoRoot, [
          '-c',
          'diff.autoRefreshIndex=false',
          'diff',
          '--no-ext-diff',
          '--no-textconv',
          '--no-renames',
          '--quiet',
          '--',
          ...scanPaths,
        ]) !== null)
    if (!scanClean) return null
  }

  let trackedListStdout = ''
  if (options.includeTrackedFileList) {
    if (batchState) {
      if (batchState.trackedList === undefined) {
        const allLs = getBatchLsEntries(batchState)
        if (allLs === null) {
          batchState.trackedList = null
        } else {
          const names = new Array<string>(allLs.length)
          for (let i = 0; i < allLs.length; i++) names[i] = allLs[i]!.rel
          batchState.trackedList = names.length > 0 ? `${names.join('\0')}\0` : ''
        }
      }
      if (batchState.trackedList === null) return null
      trackedListStdout = batchState.trackedList
    } else {
      const trackedList = gitStdout(repoRoot, ['ls-files', '-z'])
      if (trackedList === null) return null
      trackedListStdout = trackedList
    }
  }

  const hash = createHash('sha256')
  hash.update(
    `v${FORMAT_VERSION}\0${process.platform}\0${process.arch}\0${process.versions.bun ?? ''}\0${process.versions.node ?? ''}\0${options.salt ?? ''}\0`,
  )
  hash.update(ls)
  hash.update('\0DIFF\0')

  const fileMemo = new Map<string, string | null>()
  const dirty = new Set(diffFiles.split('\0').filter(Boolean))
  // diff-files skips assume-unchanged and skip-worktree paths.
  const entries = ls.split('\0')
  for (const entry of entries) {
    if (entry && entry[0] !== 'H') dirty.add(entry.slice(entry.indexOf('\t') + 1))
  }
  const getFileHash = (rel: string) => {
    const cached = fileMemo.get(rel)
    if (cached !== undefined) return cached
    const digest = fileHash(resolve(repoRoot, rel))
    fileMemo.set(rel, digest)
    return digest
  }
  for (const rel of [...dirty].sort()) {
    hash.update(`${rel}\0${getFileHash(rel) ?? 'DELETED'}\0`)
  }

  hash.update('\0UNTRACKED\0')
  for (const rel of untrackedStdout.split('\0').filter(Boolean).sort()) {
    hash.update(`${rel}\0${getFileHash(rel) ?? 'NONFILE'}\0`)
  }

  if (options.includeTrackedFileList) {
    hash.update('\0TRACKED_NAMES\0')
    hash.update(trackedListStdout)
  }

  return { scopeDigest: hash.digest('hex'), getFileHash, entries, dirty }
}

function isValidRecordedStamp(value: unknown): value is RecordedStampRecord {
  if (
    !isRecord(value) ||
    value.version !== FORMAT_VERSION ||
    typeof value.salt !== 'string' ||
    typeof value.scopeDigest !== 'string' ||
    !isRecord(value.files) ||
    !Array.isArray(value.absent) ||
    !isRecord(value.dirs)
  ) {
    return false
  }
  for (const digest of Object.values(value.files)) {
    if (typeof digest !== 'string') return false
  }
  for (const entry of value.absent) {
    if (typeof entry !== 'string') return false
  }
  for (const digest of Object.values(value.dirs)) {
    if (typeof digest !== 'string') return false
  }
  return true
}

/**
 * List all tracked workspace resolver manifests (`package.json`, `tsconfig*.json`,
 * `bunfig.toml`) so standalone host caches outside `tryHitRecordedHostCheck`
 * also invalidate when workspace `exports` or compiler path mappings change.
 */
export function collectWorkspaceResolverManifests(repoRoot: string): string[] {
  const out = gitStdout(repoRoot, [
    'ls-files',
    '-z',
    '--',
    'package.json',
    ':(glob)**/package.json',
    'tsconfig.json',
    ':(glob)**/tsconfig*.json',
    'bunfig.toml',
  ])
  if (!out) return []
  return out.split('\0').filter(Boolean).sort()
}

function collectEnclosingManifests(
  realRoot: string,
  relPaths: Iterable<string>,
): { files: string[]; absent: string[] } {
  const files = new Set<string>()
  const absent = new Set<string>()
  const visitedDirs = new Set<string>()
  for (const rel of relPaths) {
    if (rel.split('/').includes('node_modules')) continue
    let current = dirname(rel)
    while (current && current !== '.') {
      if (visitedDirs.has(current)) break
      visitedDirs.add(current)
      const absDir = resolve(realRoot, current)
      const pkgRel = `${current}/package.json`
      if (statSync(resolve(realRoot, pkgRel), { throwIfNoEntry: false })?.isFile()) {
        files.add(pkgRel)
      } else {
        absent.add(pkgRel)
      }
      let hasTsconfig = false
      try {
        for (const entry of readdirSync(absDir)) {
          if (/^tsconfig(?:\..+)?\.json$/.test(entry)) {
            const tsRel = `${current}/${entry}`
            if (statSync(resolve(realRoot, tsRel), { throwIfNoEntry: false })?.isFile()) {
              files.add(tsRel)
              if (entry === 'tsconfig.json') hasTsconfig = true
            }
          }
        }
      } catch {
        break
      }
      if (!hasTsconfig) absent.add(`${current}/tsconfig.json`)
      const next = dirname(current)
      if (next === current) break
      current = next
    }
  }
  return { files: [...files].sort(), absent: [...absent].sort() }
}

/**
 * Collect every repository file loaded in the current Bun process (`require.cache`),
 * resolved through symlinks so workspace packages imported via `node_modules/`
 * are recorded at their real `packages/...` paths.
 */
export function collectLoadedRepoFiles(repoRoot: string): string[] {
  const realRoot = realpathSync(repoRoot)
  const files = new Set<string>()
  const keys = Object.keys(createRequire(import.meta.url).cache)
  // bun leaves the running entry point out of require.cache.
  const entry = process.argv[1]
  if (entry && isAbsolute(entry) && statSync(entry, { throwIfNoEntry: false })?.isFile())
    keys.push(entry)
  for (const key of keys) {
    if (!isAbsolute(key)) continue
    let real: string
    try {
      real = realpathSync(key)
    } catch {
      continue
    }
    const rel = relative(realRoot, real).replaceAll('\\', '/')
    if (!rel || rel.startsWith('../') || isAbsolute(rel)) continue
    if (rel.split('/').includes('node_modules')) continue
    files.add(rel)
  }
  return [...files].sort()
}

/**
 * Read a newline-delimited list of paths written by a subprocess preload or
 * hook (e.g. `scripts/lib/record-loaded-modules.ts`), normalizing to repoRoot.
 */
export function readRecordedPathsFile(repoRoot: string, filePath: string): string[] {
  if (!existsSync(filePath)) return []
  const realRoot = realpathSync(repoRoot)
  const out = new Set<string>()
  for (const raw of readFileSync(filePath, 'utf8').split('\n')) {
    const line = raw.trim()
    if (!line) continue
    const rel = normalizeRepoPath(realRoot, line)
    if (rel && !rel.split('/').includes('node_modules')) out.add(rel)
  }
  return [...out].sort()
}

const SOURCE_RESOLVE_EXTS = [
  '',
  '.ts',
  '.tsx',
  '.mts',
  '.cts',
  '.js',
  '.jsx',
  '.mjs',
  '.cjs',
  '.json',
  '/index.ts',
  '/index.tsx',
  '/index.js',
  '/index.jsx',
  '/index.mjs',
  '/index.cjs',
  '/index.json',
] as const

const NON_JS_ASSET_EXT_RE =
  /\.(?:wasm|sql|css|scss|less|png|jpe?g|webp|gif|svg|ico|avif|woff2?|ttf|otf|mp4|webm|bin|node)$/i

/**
 * Compute the exact static + workspace-package import closure of one or more
 * entrypoints using esbuild's metafile. Third-party `node_modules` packages stay
 * external (they are pinned by `bun.lock` + `package.json` + `patches` in
 * `scopeDigest`), while symlinked workspace packages whose realpath lands inside
 * `repoRoot` are traversed completely.
 *
 * Returns `null` on failure so callers fail closed (never write a partial stamp).
 */
export async function collectEntryClosureFiles(
  repoRoot: string,
  entryPoints: readonly string[],
  options?: {
    alias?: Record<string, string>
  },
): Promise<string[] | null> {
  if (entryPoints.length === 0) return []
  const realRoot = realpathSync(repoRoot)
  const absEntries = entryPoints.map((entry) =>
    isAbsolute(entry) ? entry : resolve(realRoot, entry),
  )
  const recordedAssets = new Set<string>()
  const rootRequire = createRequire(join(realRoot, 'package.json'))
  const resolveWorkspacePkg = (specifier: string, resolveDir: string): string | null => {
    try {
      const req =
        resolveDir && existsSync(resolveDir)
          ? createRequire(join(resolveDir, '__resolve_probe__.js'))
          : rootRequire
      const resolved = req.resolve(specifier)
      if (!isAbsolute(resolved)) return null
      const real = realpathSync(resolved)
      const rel = relative(realRoot, real).replaceAll('\\', '/')
      if (!rel || rel.startsWith('../') || isAbsolute(rel)) return null
      if (rel.split('/').includes('node_modules')) return null
      return real
    } catch {
      return null
    }
  }

  const resolveRelativeSource = (base: string): string | null => {
    for (const suffix of SOURCE_RESOLVE_EXTS) {
      const candidate = `${base}${suffix}`
      const stat = statSync(candidate, { throwIfNoEntry: false })
      if (stat?.isFile()) return realpathSync(candidate)
    }
    return null
  }

  try {
    const { build } = await import('esbuild')
    const result = await build({
      absWorkingDir: realRoot,
      entryPoints: absEntries,
      bundle: true,
      write: false,
      metafile: true,
      outdir: join(realRoot, '.closure-probe-virtual'),
      format: 'esm',
      platform: 'node',
      target: 'es2022',
      logLevel: 'silent',
      alias: {
        '~': join(realRoot, 'src'),
        ...(options?.alias ?? {}),
      },
      plugins: [
        {
          name: 'contrast-closure-resolver',
          setup(api) {
            // keep builtins and virtual runtimes external
            api.onResolve({ filter: /^(?:node:|bun:|cloudflare:|virtual:)/ }, (args) => ({
              path: args.path,
              external: true,
            }))
            // record non-js assets inside repoRoot and keep external so esbuild doesn't choke
            api.onResolve({ filter: NON_JS_ASSET_EXT_RE }, (args) => {
              const base = args.path.startsWith('~/')
                ? join(realRoot, 'src', args.path.slice(2))
                : args.path.startsWith('.')
                  ? resolve(args.resolveDir, args.path)
                  : null
              if (base && existsSync(base)) {
                const rel = normalizeRepoPath(realRoot, base)
                if (rel) recordedAssets.add(rel)
              }
              return { path: args.path, external: true }
            })
            // resolve ~/ alias explicitly so workspace files also find src/
            api.onResolve({ filter: /^~\// }, (args) => {
              const target = resolveRelativeSource(
                join(realRoot, 'src', args.path.slice(2)),
              )
              if (target) return { path: target }
              return { path: args.path, external: true }
            })
            // bare specifiers: follow workspace packages inside repoRoot, keep 3p external
            api.onResolve({ filter: /^[^./~]/ }, (args) => {
              if (args.kind === 'entry-point') return null
              if (args.path === 'server-only') {
                return { path: args.path, external: true }
              }
              const workspacePath = resolveWorkspacePkg(args.path, args.resolveDir)
              if (workspacePath) {
                if (NON_JS_ASSET_EXT_RE.test(workspacePath)) {
                  const rel = normalizeRepoPath(realRoot, workspacePath)
                  if (rel) recordedAssets.add(rel)
                  return { path: args.path, external: true }
                }
                return { path: workspacePath }
              }
              return { path: args.path, external: true }
            })
          },
        },
      ],
    })

    const collected = new Set<string>(recordedAssets)
    for (const inputPath of Object.keys(result.metafile.inputs)) {
      const abs = isAbsolute(inputPath) ? inputPath : resolve(realRoot, inputPath)
      const rel = normalizeRepoPath(realRoot, abs)
      if (rel && !rel.split('/').includes('node_modules')) {
        collected.add(rel)
      }
    }
    const enclosing = collectEnclosingManifests(realRoot, collected)
    for (const manifest of enclosing.files) collected.add(manifest)
    return [...collected].sort()
  } catch {
    return null
  }
}

export function tryHitRecordedHostCheck(
  options: RecordedHostCheckOptions,
): { hit: true; payload: unknown } | null {
  const cacheDir = join(homedir(), '.cache/contrast-tasks', options.cacheName)
  if (!existsSync(cacheDir)) return null

  const scope = computeScopeContext(options)
  if (!scope) return null
  const { scopeDigest, getFileHash } = scope

  const realRoot = realpathSync(options.repoRoot)
  const expectedSalt = options.salt ?? ''
  const dirMemo = new Map<string, string | null>()

  const getDirHash = (rel: string): string | null => {
    const cached = dirMemo.get(rel)
    if (cached !== undefined) return cached
    const digest = hashDirectoryEntries(resolve(realRoot, rel))
    dirMemo.set(rel, digest)
    return digest
  }

  const scopePrefix = `${scopeDigest.slice(0, 16)}-`
  let candidates: Array<{ path: string; mtimeMs: number }> = []
  try {
    const names = readdirSync(cacheDir)
    const prefixed = names.filter(
      (name) =>
        name.startsWith(scopePrefix) && /^[a-f0-9]{16}-[a-f0-9]{32}\.json$/.test(name),
    )
    const legacy = names.filter((name) => /^[a-f0-9]{32,64}\.json$/.test(name))
    candidates = [...prefixed, ...legacy]
      .flatMap((name) => {
        const entryPath = join(cacheDir, name)
        const stat = statSync(entryPath, { throwIfNoEntry: false })
        return stat?.isFile() ? [{ path: entryPath, mtimeMs: stat.mtimeMs }] : []
      })
      .sort((left, right) => right.mtimeMs - left.mtimeMs)
      .slice(0, MAX_ENTRIES)
  } catch {
    return null
  }

  for (const candidate of candidates) {
    let parsed: unknown
    try {
      parsed = JSON.parse(readFileSync(candidate.path, 'utf8'))
    } catch {
      rmSync(candidate.path, { force: true })
      continue
    }
    if (!isValidRecordedStamp(parsed)) continue
    if (parsed.salt !== expectedSalt || parsed.scopeDigest !== scopeDigest) continue

    let matched = true
    for (const [rel, expectedDigest] of Object.entries(parsed.files)) {
      if (getFileHash(rel) !== expectedDigest) {
        matched = false
        break
      }
    }
    if (!matched) continue

    for (const absentRel of parsed.absent) {
      if (existsSync(resolve(realRoot, absentRel))) {
        matched = false
        break
      }
    }
    if (!matched) continue

    for (const [dirRel, expectedDirHash] of Object.entries(parsed.dirs)) {
      if (getDirHash(dirRel) !== expectedDirHash) {
        matched = false
        break
      }
    }
    if (!matched) continue

    const now = new Date()
    try {
      utimesSync(candidate.path, now, now)
    } catch {
      void 0
    }
    return { hit: true, payload: parsed.payload }
  }

  return null
}

export function writeRecordedHostCheck(
  options: RecordedHostCheckOptions,
  recorded: RecordedHostCheckInput,
): void {
  const scope = computeScopeContext(options)
  if (!scope) return
  const { scopeDigest, getFileHash } = scope

  const realRoot = realpathSync(options.repoRoot)
  const files: Record<string, string> = {}
  const dirSet = new Set<string>()
  const normalizedFiles = new Set(
    recorded.entryClosure?.length
      ? recorded.entryClosure
      : collectLoadedRepoFiles(realRoot),
  )

  const dirRealpathCache = new Map<string, string>()
  for (const raw of recorded.files) {
    if (normalizedFiles.has(raw)) continue
    const rel = normalizeRepoPath(realRoot, raw, dirRealpathCache)
    if (!rel) continue
    normalizedFiles.add(rel)
  }

  // walk up from every recorded source file and pin every enclosing package.json
  // and tsconfig*.json (plus absent ancestor package.json paths) so changing a
  // workspace package's `exports`/`imports`/`paths` always invalidates, even in
  // untracked or nested fixture trees.
  const enclosing = collectEnclosingManifests(realRoot, normalizedFiles)
  for (const manifest of enclosing.files) {
    normalizedFiles.add(manifest)
  }

  if (normalizedFiles.size === 0) return

  // the scope digest already covers the blobs of clean stage-zero regular files.
  const covered = new Set<string>()
  for (const entry of scope.entries) {
    const rel = /^H 100(?:644|755) [a-f0-9]+ 0\t(.+)$/s.exec(entry)?.[1]
    if (rel && !scope.dirty.has(rel)) covered.add(rel)
  }
  for (const rel of [...normalizedFiles].sort()) {
    if (!covered.has(rel)) {
      const digest = getFileHash(rel)
      if (!digest) return
      files[rel] = digest
    }
    // record parent directory listings for non-node_modules source files so a
    // brand-new sibling file shadowing resolution immediately invalidates.
    if (!rel.split('/').includes('node_modules')) {
      const parentRel = dirname(rel)
      if (parentRel && parentRel !== '.') dirSet.add(parentRel)
    }
  }

  for (const rawDir of recorded.dirs ?? []) {
    const rel = normalizeRepoPath(realRoot, rawDir, dirRealpathCache)
    if (rel) dirSet.add(rel)
  }

  const dirs: Record<string, string> = {}
  for (const dirRel of [...dirSet].sort()) {
    const dirHash = hashDirectoryEntries(resolve(realRoot, dirRel))
    if (!dirHash) return
    dirs[dirRel] = dirHash
  }

  const absentSet = new Set<string>()
  for (const rawAbsent of [...(recorded.absent ?? []), ...enclosing.absent]) {
    const rel = normalizeRepoPath(realRoot, rawAbsent, dirRealpathCache)
    if (rel && !existsSync(resolve(realRoot, rel))) {
      absentSet.add(rel)
    }
  }

  const record: RecordedStampRecord = {
    version: FORMAT_VERSION,
    salt: options.salt ?? '',
    scopeDigest,
    files,
    absent: [...absentSet].sort(),
    dirs,
    ...(recorded.payload !== undefined ? { payload: recorded.payload } : {}),
  }

  const stem = createHash('sha256')
    .update(
      JSON.stringify({
        v: FORMAT_VERSION,
        salt: record.salt,
        scopeDigest: record.scopeDigest,
        files: record.files,
        absent: record.absent,
        dirs: record.dirs,
      }),
    )
    .digest('hex')
    .slice(0, 48)

  const cacheDir = join(homedir(), '.cache/contrast-tasks', options.cacheName)
  const target = join(cacheDir, `${scopeDigest.slice(0, 16)}-${stem.slice(0, 32)}.json`)
  const tmp = `${target}.${process.pid}.${randomUUID()}.tmp`

  try {
    mkdirSync(cacheDir, { recursive: true })
    writeFileSync(tmp, JSON.stringify(record), 'utf8')
    renameSync(tmp, target)
    const entries = readdirSync(cacheDir)
      .filter((name) =>
        /^(?:[a-f0-9]{16}-[a-f0-9]{32}|[a-f0-9]{32,64})\.json$/.test(name),
      )
      .flatMap((name) => {
        const entryPath = join(cacheDir, name)
        const stat = statSync(entryPath, { throwIfNoEntry: false })
        return stat?.isFile() ? [{ path: entryPath, mtimeMs: stat.mtimeMs }] : []
      })
      .sort((left, right) => right.mtimeMs - left.mtimeMs)
    for (const stale of entries.slice(MAX_ENTRIES)) {
      rmSync(stale.path, { force: true })
    }
  } catch {
    rmSync(tmp, { force: true })
  }
}

/**
 * Collect every non-node_modules repo file loaded by a TypeScript project
 * (including `import type`, `export type`, `/// <reference>`, and ambient `.d.ts`
 * files) using the pinned TypeScript 7 compiler. Returns `null` on failure so
 * callers fail closed.
 */
export function collectTsconfigProgramFiles(
  repoRoot: string,
  tsconfigPath: string,
): string[] | null {
  const realRoot = realpathSync(repoRoot)
  const tscBin = join(realRoot, 'node_modules/.bin/tsc')
  if (!existsSync(tscBin)) return null
  const result = spawnSync(tscBin, ['--project', tsconfigPath, '--listFilesOnly'], {
    cwd: realRoot,
    encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024,
    env: {
      ...process.env,
      GOMAXPROCS:
        process.env.GOMAXPROCS ??
        String(Math.min(4, Math.max(1, availableParallelism()))),
    },
  })
  if (result.status !== 0) return null
  const files = new Set<string>()
  const dirRealpathCache = new Map<string, string>()
  for (const line of result.stdout.split('\n')) {
    const trimmed = line.trim()
    if (!trimmed) continue
    const rel = normalizeRepoPath(realRoot, trimmed, dirRealpathCache)
    if (!rel || rel.split('/').includes('node_modules')) continue
    files.add(rel)
  }
  return files.size > 0 ? [...files].sort() : null
}

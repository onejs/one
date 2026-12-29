#!/usr/bin/env bun
// a published package's built output must never reference a workspace package
// that is `private: true` — those exist in this repo and nowhere else, so the
// reference resolves fine here and throws ERR_MODULE_NOT_FOUND on every real
// npm install.
//
// this used to be a single hardcoded assertion in sootsim's pack-smoke, added
// after @peach/compat escaped into the CLI bundle and crashed `sootsim compat`
// for every published user. the same hazard applies to every private workspace
// package and every built entry, so the check reads the workspace instead of
// naming one package.
//
// public editor types must also exclude implementation files from private
// packages, including source reached through another package's relative imports.
//
// usage:
//   bun scripts/check/private-package-leak.ts packages/peachsim packages/contrast public

import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { extname, join, posix, relative, resolve } from 'node:path'
import { parse, parseSync, Visitor, type ParseResult } from 'oxc-parser'
import { isRecord } from '../../src/helpers/objectGuards'
import type { Metafile, OutputFile } from 'esbuild'

const REPO = resolve(import.meta.dir, '../..')

// bind public output bytes to the actual contributing input graph.
export function publicOriginReceipt(
  metafile: Metafile,
  files: readonly OutputFile[],
  outputRoot: string,
  generatedInputs: Record<string, readonly string[]> = {},
): string {
  const outputs: Record<string, { sha256: string; inputs: string[] }> = {}
  const rejected = new Set<string>()
  function origin(metafilePath: string): string {
    // esbuild names an import that carries attributes `<path> with { type: 'json' }`.
    const path = metafilePath.replace(/ with \{.*\}$/, '')
    const declared = relative(REPO, resolve(path))
    if (declared.startsWith('packages/peach-engine/'))
      throw new Error(`[private-package-leak] bundled private engine input: ${declared}`)
    const input = relative(REPO, realpathSync(resolve(path)))
    if (input === '..' || input.startsWith('../'))
      throw new Error(`bundle input is outside the selected source tree: ${path}`)
    return input
  }
  const outputOrigins = new Map(
    Object.entries(metafile.outputs).map(([path, metadata]) => [resolve(path), metadata]),
  )
  for (const file of files) {
    const metadata = outputOrigins.get(file.path)
    if (!metadata) throw new Error(`missing bundle origins for ${file.path}`)
    const inputs = Object.entries(metadata.inputs)
      .filter(([, input]) => input.bytesInOutput > 0)
      .flatMap(([path]) => {
        if (!path.startsWith('<define:')) return [origin(path)]
        const sources = generatedInputs[path]
        if (!sources?.length)
          throw new Error(`missing generated input origins for ${path}`)
        return sources.map(origin)
      })
    for (const input of inputs) {
      if (input.startsWith('packages/peach-engine/')) {
        rejected.add(input)
      }
    }
    outputs[relative(outputRoot, file.path)] = {
      sha256: createHash('sha256').update(file.contents).digest('hex'),
      inputs,
    }
  }
  if (rejected.size) {
    const visited = new Set<string>()
    function parents(input: string): string {
      if (visited.has(input)) return input
      visited.add(input)
      const importers = Object.entries(metafile.inputs).filter(([, record]) =>
        record.imports.some((edge) => relative(REPO, resolve(edge.path)) === input),
      )
      return (
        input +
        (importers.length
          ? ' <- [' +
            importers.map(([path]) => parents(relative(REPO, resolve(path)))).join(', ') +
            ']'
          : '')
      )
    }
    throw new Error(
      `[private-package-leak] bundled private engine inputs: ${[...rejected].map(parents).join('; ')}`,
    )
  }
  return JSON.stringify({ version: 1, outputs }, null, 2) + '\n'
}

/** every workspace package with `private: true`, including its directory alias. */
function privateWorkspacePackages(): { name: string; directory: string }[] {
  const packages: { name: string; directory: string }[] = []
  for (const entry of readdirSync(join(REPO, 'packages'), { withFileTypes: true })) {
    if (!entry.isDirectory()) continue
    try {
      const pkg = JSON.parse(
        readFileSync(join(REPO, 'packages', entry.name, 'package.json'), 'utf8'),
      ) as { name?: string; private?: boolean }
      if (pkg.private && pkg.name)
        packages.push({ name: pkg.name, directory: entry.name })
    } catch {}
  }
  return packages.sort((a, b) => a.name.localeCompare(b.name))
}

export interface Leak {
  file: string
  packageName: string
}

const jsImportScanner =
  typeof Bun !== 'undefined' ? new Bun.Transpiler({ loader: 'js' }) : null

function scanImports(code: string) {
  // bun skips calls with extra arguments. let oxc handle ambiguous first arguments,
  // comments between tokens and esbuild's shim.
  const needsVisitor =
    /\b__require\b|\brequire\s*(?:\?\.\s*)?(?:\/|\(\s*(?:\/|"[^"\\]*(?:\\|"\s*[,/])|'[^'\\]*(?:\\|'\s*[,/])))/.test(
      code,
    )
  if (!jsImportScanner || needsVisitor) return
  try {
    return jsImportScanner.scanImports(code)
  } catch {
    // valid JavaScript such as a CLI hashbang can be unsupported by the scanner.
    return undefined
  }
}

/** module names a built file loads: static import and re-export declarations, import(),
 *  and require calls including esbuild's __require shim. strings and comments are not loads. */
function extractExternalPackages(
  file: string,
  code: string,
  parsed: ParseResult,
): string[] {
  if (parsed.errors.length > 0)
    throw new Error(
      `${relative(REPO, file)} does not parse: ${parsed.errors[0]?.message}`,
    )
  if (
    parsed.comments.some(({ value }) =>
      /^[#@]\s*sourceMappingURL\s*=/.test(value.trimStart()),
    )
  )
    throw new Error(relative(REPO, file) + ' contains a source map directive')
  const packages = new Set<string>()
  const add = (name: string) => {
    if (!name || /^[.#/]/.test(name) || name.startsWith('node:')) return
    packages.add(name.split('/', name.startsWith('@') ? 2 : 1).join('/'))
  }
  const imports = scanImports(code)
  if (imports) {
    for (const imp of imports) add(imp.path)
    return [...packages]
  }
  const literal = (node: unknown) => {
    if (isRecord(node) && node.type === 'Literal' && typeof node.value === 'string')
      add(node.value)
  }
  new Visitor({
    ImportDeclaration: (node) => literal(node.source),
    ExportAllDeclaration: (node) => literal(node.source),
    ExportNamedDeclaration: (node) => literal(node.source),
    ImportExpression: (node) => literal(node.source),
    CallExpression(node) {
      if (node.callee.type === 'Identifier' && /^(__)?require$/.test(node.callee.name))
        literal(node.arguments[0])
    },
  }).visit(parsed.program)
  return [...packages]
}

const MODULE_LOAD_CACHE_PATH = join(
  homedir(),
  '.cache/contrast-tasks/private-package-leak-v4.json',
)
const MAX_MODULE_LOAD_CACHE_ENTRIES = 4096

function moduleLoadCacheDisabled(): boolean {
  return (
    process.argv.includes('--no-cache') || process.env.CONTRAST_NO_CHECK_CACHE === '1'
  )
}

function readModuleLoadCache(): Map<string, string[]> {
  const cache = new Map<string, string[]>()
  if (moduleLoadCacheDisabled() || !existsSync(MODULE_LOAD_CACHE_PATH)) return cache
  try {
    const parsed: unknown = JSON.parse(readFileSync(MODULE_LOAD_CACHE_PATH, 'utf8'))
    if (!isRecord(parsed) || parsed.version !== 1 || !isRecord(parsed.entries)) {
      return cache
    }
    for (const [key, value] of Object.entries(parsed.entries)) {
      if (
        Array.isArray(value) &&
        value.every((item): item is string => typeof item === 'string')
      ) {
        cache.set(key, value)
      }
    }
  } catch {
    return new Map()
  }
  return cache
}

function writeModuleLoadCache(additions: Map<string, string[]>): void {
  if (moduleLoadCacheDisabled() || additions.size === 0) return
  const merged = readModuleLoadCache()
  for (const [key, value] of additions) {
    merged.delete(key)
    merged.set(key, value)
  }
  while (merged.size > MAX_MODULE_LOAD_CACHE_ENTRIES) {
    const oldest = merged.keys().next().value
    if (oldest === undefined) break
    merged.delete(oldest)
  }
  const tmp = `${MODULE_LOAD_CACHE_PATH}.${process.pid}.${randomUUID()}.tmp`
  try {
    mkdirSync(join(homedir(), '.cache/contrast-tasks'), { recursive: true })
    writeFileSync(
      tmp,
      JSON.stringify({ version: 1, entries: Object.fromEntries(merged) }),
      'utf8',
    )
    renameSync(tmp, MODULE_LOAD_CACHE_PATH)
  } catch {
    rmSync(tmp, { force: true })
  }
}

function preparePackageLeakScan(packageDir: string, packedFiles?: Iterable<string>) {
  packageDir = resolve(packageDir)
  const manifest = JSON.parse(readFileSync(join(packageDir, 'package.json'), 'utf8'))
  const self: unknown = manifest.name
  const declared = new Set([
    self,
    ...Object.keys(manifest.dependencies ?? {}),
    ...Object.keys(manifest.peerDependencies ?? {}),
  ])
  // a package importing itself resolves to the published package
  const privateNames = new Set(
    privateWorkspacePackages()
      .map((pkg) => pkg.name)
      .filter((name) => name !== self),
  )
  const requireOrigins = self === 'peachsim'
  const certified = new Map<string, Set<string>>()
  for (const directory of ['dist-cli', 'dist-lib']) {
    const base = join(packageDir, directory)
    if (!statSync(base, { throwIfNoEntry: false })?.isDirectory()) continue
    for (const name of readdirSync(base).filter((name) =>
      /^public-origins.*\.json$/.test(name),
    )) {
      const value: unknown = JSON.parse(readFileSync(join(base, name), 'utf8'))
      if (!isRecord(value) || value.version !== 1 || !isRecord(value.outputs))
        throw new Error(`invalid public origin receipt ${name}`)
      for (const [file, record] of Object.entries(value.outputs)) {
        if (
          !isRecord(record) ||
          typeof record.sha256 !== 'string' ||
          !Array.isArray(record.inputs)
        )
          throw new Error(`invalid output origin ${file}`)
        if (
          record.inputs.some(
            (input) =>
              typeof input !== 'string' || input.startsWith('packages/peach-engine/'),
          )
        )
          throw new Error(`private engine origin in ${file}`)
        const target = resolve(base, file)
        if (!target.startsWith(base + '/')) throw new Error(`invalid output path ${file}`)
        const hashes = certified.get(target) ?? new Set<string>()
        hashes.add(record.sha256)
        certified.set(target, hashes)
      }
    }
  }
  const moduleLoadCache = readModuleLoadCache()
  const newCacheEntries = new Map<string, string[]>()
  const leaks: Leak[] = []
  let scannedFiles = 0

  const packed =
    requireOrigins &&
    (packedFiles !== undefined || packageDir !== join(REPO, 'packages/peachsim'))
  const directories = packed ? ['.'] : ['dist-cli', 'dist-lib', 'dist-types']
  const files =
    packedFiles ??
    directories.flatMap((dir) => {
      const base = join(packageDir, dir)
      if (!statSync(base, { throwIfNoEntry: false })?.isDirectory()) return []
      return readdirSync(base, { recursive: true, withFileTypes: true })
        .filter((entry) => !entry.isDirectory())
        .map((entry) => relative(packageDir, join(entry.parentPath, entry.name)))
    })
  const uncached = new Map<string, { full: string; code: string }>()
  const pending: Array<{ full: string; cacheKey: string }> = []
  const recordPackages = (full: string, packages: readonly string[]) => {
    const referenced = new Set<string>()
    for (const pkg of packages) {
      if (privateNames.has(pkg)) referenced.add(pkg)
      // a workspace link can hide a missing dependency even when that package is public.
      else if (packed && !declared.has(pkg)) {
        const link = join(REPO, 'node_modules', pkg)
        if (existsSync(link) && !realpathSync(link).includes('/node_modules/'))
          referenced.add(pkg)
      }
    }
    for (const name of referenced)
      leaks.push({ file: relative(REPO, full), packageName: name })
  }
  for (const file of files) {
    const full = join(packageDir, file)
    if (
      requireOrigins &&
      /\.(?:[cm]?tsx?|map)$/i.test(file) &&
      !/\.d\.[cm]?ts$/i.test(file)
    ) {
      leaks.push({
        file: relative(REPO, full),
        packageName: file.endsWith('.map') ? 'source map' : 'implementation TypeScript',
      })
      continue
    }
    if (
      packed &&
      !/^(?:install\.(?:mjs|sh)|(?:package|runtime-companion)\.json|LICENSE|README\.md|dist-types\/.+\.d\.ts|skills\/.+\.md)$/.test(
        file,
      )
    ) {
      leaks.push({
        file: relative(REPO, full),
        packageName: 'private CLI or compiler artifact',
      })
      continue
    }
    if (!/\.[cm]?js$/.test(file)) continue
    let code: string
    try {
      code = readFileSync(full, 'utf8')
    } catch (error) {
      // a concurrent build can remove a listed file before it is read; a removed file ships nothing.
      if (isRecord(error) && error.code === 'ENOENT') continue
      throw error
    }
    if (packed || file !== 'install.mjs') scannedFiles++
    const digest = createHash('sha256').update(code).digest('hex')
    if (requireOrigins && file !== 'install.mjs' && !certified.get(full)?.has(digest)) {
      leaks.push({
        file: relative(REPO, full),
        packageName: 'uncertified bundle origin',
      })
    }
    const cacheKey = `${extname(full)}:${digest}`
    const cached = moduleLoadCache.get(cacheKey)
    if (cached) recordPackages(full, cached)
    else {
      if (!uncached.has(cacheKey)) uncached.set(cacheKey, { full, code })
      pending.push({ full, cacheKey })
    }
  }
  if (scannedFiles === 0) {
    throw new Error(`${relative(REPO, packageDir)} has no built JavaScript to scan`)
  }
  const finish = () => {
    for (const { full, cacheKey } of pending)
      recordPackages(full, newCacheEntries.get(cacheKey)!)
    writeModuleLoadCache(newCacheEntries)
    return leaks
  }
  const record = (key: string, parsed: ParseResult) => {
    const { full, code } = uncached.get(key)!
    newCacheEntries.set(key, extractExternalPackages(full, code, parsed))
  }
  return { uncached, record, finish }
}

/** scan a package's built output (dist-cli/, dist-lib/) for
 *  imports/requires of private workspace packages. */
export function findPrivatePackageLeaks(
  packageDir: string,
  packedFiles?: Iterable<string>,
): Leak[] {
  const { uncached, record, finish } = preparePackageLeakScan(packageDir, packedFiles)
  for (const [key, { full, code }] of uncached) {
    record(key, parseSync(full, code, { sourceType: 'unambiguous' }))
  }
  return finish()
}

async function findPrivatePackageLeaksAsync(packageDir: string): Promise<Leak[]> {
  const { uncached, record, finish } = preparePackageLeakScan(packageDir)
  const work = uncached.entries()
  await Promise.all(
    Array.from({ length: Math.min(8, uncached.size) }, async () => {
      for (const [key, { full, code }] of work) {
        record(key, await parse(full, code, { sourceType: 'unambiguous' }))
      }
    }),
  )
  return finish()
}

/** editor bundles may publish declarations and package metadata, never private source. */
export function findPrivateEditorTypeLeaks(publicDir: string): Leak[] {
  const privatePackages = privateWorkspacePackages()
  const leaks: Leak[] = []
  let scannedFiles = 0
  const scan = (file: string) => {
    const bundle: unknown = JSON.parse(readFileSync(file, 'utf8'))
    if (!isRecord(bundle)) throw new Error(`${file} is not an editor type bundle`)
    scannedFiles++
    for (const [uri, content] of Object.entries(bundle)) {
      if (typeof content !== 'string' || !uri.startsWith('file:///')) continue
      const path = posix.normalize(decodeURIComponent(uri.slice('file://'.length)))
      // declarations, manifests and tsconfig presets describe types, not implementation
      if (
        /\.d\.(ts|mts|cts)$/.test(path) ||
        path.endsWith('/package.json') ||
        /\/tsconfig\/[^/]+\.json$/.test(path)
      )
        continue
      for (const pkg of privatePackages) {
        if (
          !path.startsWith(`/node_modules/${pkg.name}/`) &&
          !path.startsWith(`/node_modules/${pkg.directory}/`) &&
          !path.startsWith(`/packages/${pkg.directory}/`)
        )
          continue
        leaks.push({ file: `${relative(REPO, file)}: ${uri}`, packageName: pkg.name })
      }
    }
  }
  scan(join(publicDir, 'editor-types.json'))
  const walk = (dir: string) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const full = join(dir, entry.name)
      if (entry.isDirectory()) walk(full)
      else if (entry.name.endsWith('.json')) scan(full)
    }
  }
  walk(join(publicDir, 'editor-types'))
  if (scannedFiles < 2)
    throw new Error(`${publicDir} has no editor type packages to scan`)
  return leaks
}

export function assertPrivateEditorTypes(publicDir: string): void {
  const leaks = findPrivateEditorTypeLeaks(publicDir)
  if (leaks.length > 0) {
    throw new Error(
      `[private-package-leak] editor types contain ${leaks.length} private implementation files:\n` +
        leaks
          .slice(0, 10)
          .map((leak) => `${leak.file} (${leak.packageName})`)
          .join('\n'),
    )
  }
}

if (import.meta.main) {
  const dirs = process.argv.slice(2).filter((arg) => arg !== '--no-cache')
  if (dirs.length === 0) {
    console.error(
      'usage: bun scripts/check/private-package-leak.ts <packageDir|public>...',
    )
    process.exit(2)
  }
  let failed = false
  for (const dir of dirs) {
    const packageDir = resolve(REPO, dir)
    const leaks =
      packageDir === join(REPO, 'public')
        ? findPrivateEditorTypeLeaks(packageDir)
        : await findPrivatePackageLeaksAsync(packageDir)
    const counts = new Map<string, number>()
    for (const leak of leaks) {
      const count = (counts.get(leak.packageName) ?? 0) + 1
      counts.set(leak.packageName, count)
      if (count <= 10)
        console.error(
          leak.packageName === 'uncertified bundle origin'
            ? `[private-package-leak] ${leak.file} has no matching bundle origin receipt`
            : `[private-package-leak] ${leak.file} failed the public package check (${leak.packageName})`,
        )
    }
    for (const [name, count] of counts) {
      console.error(
        `[private-package-leak] ${dir}: ${count} ${name} finding(s)` +
          (count > 10 ? ' (first 10 shown)' : ''),
      )
    }
    if (counts.has('uncertified bundle origin'))
      console.error(
        '[private-package-leak] retain the original chunk receipts or rebuild into a fresh output root; existing receipts must match the exact output bytes',
      )
    if (leaks.length > 0) failed = true
    if (leaks.length === 0) {
      console.log(`[private-package-leak] ${dir}: clean`)
    }
  }
  process.exit(failed ? 1 : 0)
}

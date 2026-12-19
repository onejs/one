// the pinned upstream sources an engine build compiles beside Skia (rive-runtime,
// PDFium and LightUSD with the libraries they build against): each manifest records
// its sources by revision and content digest and the source lists, defines and
// forced includes upstream's own build uses, written by
// scripts/generate-rive-runtime.ts and scripts/generate-pdfium.ts.
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  readlinkSync,
  renameSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'

export interface UpstreamSource {
  // `owner/name` on GitHub, or a gitiles repository url
  repository: string
  revision: string
  // the GitHub archive's sha256, or the digest of a gitiles archive's extracted tree
  sha256: string
  // `<source>/path` this source is placed at inside another, as upstream's checkout does
  mount?: string
}

export interface UpstreamLibrary {
  name: string
  language: 'c' | 'c++'
  // `<source>/path`, relative to a pinned source
  sources: string[]
  // the sources upstream compiles for macOS instead, where its platform layer differs
  darwinSources?: string[]
  includes: string[]
  defines: string[]
  forceIncludes: string[]
  // compiler flags upstream's build gives this library over the engine's own
  flags?: string[]
}

export interface UpstreamManifest {
  sources: Record<string, UpstreamSource>
  libraries: UpstreamLibrary[]
}

export const upstreamManifests = {
  rive: resolve(import.meta.dirname, '../vendor/rive/runtime.json'),
  pdfium: resolve(import.meta.dirname, '../vendor/pdfium/runtime.json'),
  usd: resolve(import.meta.dirname, '../vendor/usd/runtime.json'),
}
export type UpstreamName = keyof typeof upstreamManifests

// recipes run in a builder checkout with no installed packages, so the
// manifest is checked by hand at this boundary
const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value)
const isStrings = (value: unknown): value is string[] =>
  Array.isArray(value) && value.every((item) => typeof item === 'string')
const isSource = (value: unknown): value is UpstreamSource =>
  isRecord(value) &&
  typeof value.repository === 'string' &&
  typeof value.revision === 'string' &&
  /^[0-9a-f]{40}$/.test(value.revision) &&
  typeof value.sha256 === 'string' &&
  /^[0-9a-f]{64}$/.test(value.sha256) &&
  (value.mount === undefined || typeof value.mount === 'string')
const isLibrary = (value: unknown): value is UpstreamLibrary =>
  isRecord(value) &&
  typeof value.name === 'string' &&
  (value.language === 'c' || value.language === 'c++') &&
  isStrings(value.sources) &&
  (value.darwinSources === undefined || isStrings(value.darwinSources)) &&
  isStrings(value.includes) &&
  isStrings(value.defines) &&
  isStrings(value.forceIncludes) &&
  (value.flags === undefined || isStrings(value.flags))
const isManifest = (value: unknown): value is UpstreamManifest =>
  isRecord(value) &&
  isRecord(value.sources) &&
  Object.values(value.sources).every(isSource) &&
  Array.isArray(value.libraries) &&
  value.libraries.every(isLibrary)

export function readUpstreamManifest(name: UpstreamName): UpstreamManifest {
  const path = upstreamManifests[name]
  const manifest: unknown = JSON.parse(readFileSync(path, 'utf8'))
  if (!isManifest(manifest)) throw new Error(`${path} is malformed`)
  return manifest
}

const isGitiles = (repository: string) => repository.startsWith('https://')

export const upstreamArchiveUrl = ({ repository, revision }: UpstreamSource) =>
  isGitiles(repository)
    ? `${repository}/+archive/${revision}.tar.gz`
    : `https://codeload.github.com/${repository}/tar.gz/${revision}`

// gitiles regenerates its archives, so a gitiles source pins its extracted files
export function treeDigest(root: string): string {
  const entries: string[] = []
  const walk = (directory: string, prefix: string) => {
    for (const name of readdirSync(directory).sort()) {
      const path = join(directory, name)
      const relative = prefix ? `${prefix}/${name}` : name
      const stat = lstatSync(path)
      if (stat.isSymbolicLink()) entries.push(`${relative} -> ${readlinkSync(path)}`)
      else if (stat.isDirectory()) walk(path, relative)
      else
        entries.push(
          `${relative} ${createHash('sha256').update(readFileSync(path)).digest('hex')}`,
        )
    }
  }
  walk(root, '')
  return createHash('sha256').update(entries.join('\n')).digest('hex')
}

// downloads and unpacks one source, answering the digest it pins
export function unpackUpstream(source: UpstreamSource, into: string): string {
  mkdirSync(into, { recursive: true })
  const archive = `${into}.tar.gz`
  execFileSync(
    'curl',
    [
      '--fail',
      '--silent',
      '--show-error',
      '--location',
      '--retry',
      '3',
      '--output',
      archive,
      upstreamArchiveUrl(source),
    ],
    { windowsHide: true },
  )
  const gitiles = isGitiles(source.repository)
  const archived = createHash('sha256').update(readFileSync(archive)).digest('hex')
  execFileSync(
    'tar',
    ['xzf', archive, '-C', into, ...(gitiles ? [] : ['--strip-components=1'])],
    { windowsHide: true },
  )
  rmSync(archive)
  return gitiles ? treeDigest(into) : archived
}

// the extracted tree of one pinned source, fetched once per builder
function fetchUpstream(name: string, source: UpstreamSource) {
  const root = join(homedir(), 'builders/upstream', `${name}-${source.revision}`)
  if (existsSync(join(root, '.complete'))) return root
  const staging = `${root}.${process.pid}`
  rmSync(staging, { recursive: true, force: true })
  const digest = unpackUpstream(source, staging)
  if (digest !== source.sha256)
    throw new Error(
      `${source.repository}@${source.revision} is ${digest}, pinned ${source.sha256}`,
    )
  writeFileSync(join(staging, '.complete'), '')
  // headless and graphite can finish the same cold checkout concurrently.
  try {
    renameSync(staging, root)
  } catch (error) {
    rmSync(staging, { recursive: true, force: true })
    if (!existsSync(join(root, '.complete'))) throw error
  }
  return root
}

export interface UpstreamUnit {
  source: string
  language: 'c' | 'c++'
  // the library's includes, defines and forced includes as compiler flags
  flags: string[]
  library: string
  // the unit's pinned path as a file name
  label: string
}

// every translation unit the engine compiles from a manifest for wasm and Linux,
// or for macOS, with absolute paths
export function upstreamUnits(
  name: UpstreamName,
  target: 'portable' | 'darwin' = 'portable',
): UpstreamUnit[] {
  const manifest = readUpstreamManifest(name)
  const roots = Object.fromEntries(
    Object.entries(manifest.sources).map(([source, pinned]) => [
      source,
      fetchUpstream(source, pinned),
    ]),
  )
  const path = (relative: string) => {
    const [source, ...rest] = relative.split('/')
    const root = roots[source!]
    if (!root) throw new Error(`${name} manifest names unknown source ${source}`)
    return join(root, ...rest)
  }
  for (const [source, { mount }] of Object.entries(manifest.sources)) {
    if (!mount) continue
    const at = path(mount)
    if (existsSync(at)) continue
    mkdirSync(dirname(at), { recursive: true })
    try {
      symlinkSync(roots[source]!, at)
    } catch (error) {
      if (
        !lstatSync(at, { throwIfNoEntry: false })?.isSymbolicLink() ||
        readlinkSync(at) !== roots[source]
      )
        throw error
    }
  }
  // our replacements for upstream headers, found before upstream's own
  const shims =
    name === 'usd' ? [resolve(import.meta.dirname, '../native/peach/usd/shims')] : []
  return manifest.libraries.flatMap((library) => {
    const flags = [
      ...(library.language === 'c++' ? shims.map((include) => `-I${include}`) : []),
      ...library.includes.map((include) => `-I${path(include)}`),
      ...library.defines.map((define) => `-D${define}`),
      ...library.forceIncludes.flatMap((header) => ['-include', header]),
      ...(library.flags ?? []),
    ]
    const sources = (target === 'darwin' && library.darwinSources) || library.sources
    return sources.map((source) => ({
      source: path(source),
      language: library.language,
      flags,
      library: library.name,
      label: source.replaceAll('/', '-'),
    }))
  })
}

// the flags an engine unit that calls into a library compiles with: the
// library's own, so its types have the same layout on both sides
export function upstreamClientFlags(name: UpstreamName, library: string): string[] {
  const unit = upstreamUnits(name).find((candidate) => candidate.library === library)
  if (!unit) throw new Error(`${name} manifest has no ${library} library`)
  return unit.flags
}

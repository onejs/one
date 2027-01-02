// a backend manifest is producer output: the committed revisions and the hashes
// of the inputs that built it, then the identity of every artifact it shipped.
// `--write` produces all three from the artifacts at their consumer paths;
// build-canvaskit.sh produces one from its delivery directory.
// run it with node: the gzip sizes it records follow node's zlib.
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { gzipSync } from 'node:zlib'
import {
  canvasKitWorldDelivery,
  canvasKitWorldWasm,
  worldWasmArtifacts,
} from '../core-abi/world/wasmArtifacts.ts'
import { readCanvasKitAotBindings } from './canvaskit-aot-contract.ts'
import { recipePins, variants } from './canvaskit-build-contract.ts'
import { files, reader, sha } from './canvaskit-build-utils.ts'

export type CanvasKitBackend = 'graphite' | 'headless'

export function isCanvasKitBackend(value: unknown): value is CanvasKitBackend {
  return value === 'graphite' || value === 'headless'
}
export type CanvasKitManifest = Record<string, string | number>

const revisionFields = {
  graphite: [
    'skiaUpstreamRevision',
    'dawnRevision',
    'webgpuHeadersRevision',
    'emsdkRevision',
  ],
  headless: ['skiaUpstreamRevision', 'emsdkRevision'],
} satisfies Record<CanvasKitBackend, string[]>

export const canvasKitRevisionsPath = (engine: string) =>
  join(engine, 'vendor/canvaskit-revisions.json')

export function canvasKitRevisions(
  engine: string,
  backend: CanvasKitBackend,
): Record<string, string> {
  const value: unknown = JSON.parse(readFileSync(canvasKitRevisionsPath(engine), 'utf8'))
  if (!value || typeof value !== 'object' || Array.isArray(value))
    throw Error('canvaskit-revisions.json: expected a JSON object')
  const all = Object.fromEntries(Object.entries(value))
  if (JSON.stringify(Object.keys(all).sort()) !== JSON.stringify([...variants].sort()))
    throw Error('canvaskit-revisions.json: expected exactly ' + variants.join(', '))
  const entry: unknown = all[backend]
  if (!entry || typeof entry !== 'object' || Array.isArray(entry))
    throw Error(`canvaskit-revisions.json ${backend}: expected a JSON object`)
  const fields = Object.fromEntries(Object.entries(entry))
  const expected = revisionFields[backend]
  if (JSON.stringify(Object.keys(fields).sort()) !== JSON.stringify([...expected].sort()))
    throw Error(`canvaskit-revisions.json ${backend}: expected ${expected.join(', ')}`)
  const revisions: Record<string, string> = {}
  for (const field of expected) {
    const revision = fields[field]
    if (typeof revision !== 'string' || !/^[a-f0-9]{40}$/.test(revision))
      throw Error(`canvaskit-revisions.json ${backend}.${field}: expected a git revision`)
    revisions[field] = revision
  }
  return revisions
}

const TREE_SHA_CACHE_DIR = join(homedir(), '.cache', 'peach-tree-sha256')
const HEX_40 = /^[0-9a-f]{40}$/
const HEX_64 = /^[0-9a-f]{64}$/

function cleanGitTreeKey(root: string, skip?: string): string | null {
  const tree = spawnSync('git', ['-C', root, 'rev-parse', 'HEAD:./'], {
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'ignore'],
  })
  if (tree.status !== 0) return null
  const oid = tree.stdout.trim()
  if (!HEX_40.test(oid)) return null
  const status = spawnSync(
    'git',
    [
      '-C',
      root,
      'status',
      '--porcelain',
      '--untracked-files=all',
      '--ignored=matching',
      '--',
      '.',
    ],
    { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] },
  )
  if (status.status !== 0 || status.stdout !== '') return null
  return skip ? `${oid}-${sha(skip).slice(0, 16)}` : oid
}

function treeSha256(root: string, skip?: string): string {
  const cacheKey = cleanGitTreeKey(root, skip)
  const cachePath = cacheKey ? join(TREE_SHA_CACHE_DIR, cacheKey) : null
  if (cachePath && existsSync(cachePath)) {
    const cached = readFileSync(cachePath, 'utf8').trim()
    if (HEX_64.test(cached)) return cached
  }
  const hash = createHash('sha256')
  let hasSymlink = false
  for (const path of files(root)) {
    const name = relative(root, path)
    if (skip && name.startsWith(skip)) continue
    if (cachePath && !hasSymlink && lstatSync(path).isSymbolicLink()) hasSymlink = true
    hash.update(name).update('\0').update(readFileSync(path))
  }
  const digest = hash.digest('hex')
  if (cachePath && !hasSymlink) {
    const tmp = `${cachePath}.${process.pid}.tmp`
    try {
      mkdirSync(TREE_SHA_CACHE_DIR, { recursive: true })
      writeFileSync(tmp, `${digest}\n`)
      renameSync(tmp, cachePath)
    } catch {
      rmSync(tmp, { force: true })
    }
  }
  return digest
}

export const nativeSourcesSha256 = (engine: string) => treeSha256(join(engine, 'native'))
export const skiaSourcesSha256 = (engine: string) => treeSha256(join(engine, 'skia'))
// native and guest Skia libraries never build the wasm CanvasKit module (gn adds it only
// under is_canvaskit), so its edits keep their archives; its peach/ headers key them apart
export const nativeSkiaSourcesSha256 = (engine: string) =>
  treeSha256(join(engine, 'skia'), 'modules/canvaskit/')
// the web-only half of shared Skia files, which the guest's wasm Skia also compiles
export const wasmSkiaSourcesSha256 = (engine: string) =>
  treeSha256(join(engine, 'skia/modules/canvaskit/wasm'))
export const directWebGpuSha256 = (engine: string) => {
  const hash = createHash('sha256')
  for (const path of [
    'core-abi/gpu/web/direct_webgpu.cpp',
    'core-abi/gpu/web/direct-webgpu-library.ts',
    'core-abi/gpu/web/webgpu-enums.ts',
    '../one-runtime/src/globals/browser-webgpu/webgpu-enums.json',
  ])
    hash
      .update(path)
      .update('\0')
      .update(readFileSync(join(engine, path)))
  return hash.digest('hex')
}

// shipped artifact fields, keyed by their path under the engine.
export function canvasKitArtifactFields(backend: CanvasKitBackend) {
  const assets = backend === 'headless' ? 'vendor' : 'public'
  return [
    ['javascript', `vendor/canvaskit-${backend}.js`],
    ...(backend === 'graphite'
      ? [
          ['aotBindings', 'vendor/canvaskit-graphite.aot.json'] as const,
          ['servicesJavascript', 'vendor/canvaskit-services.mjs'] as const,
          ['servicesWasm', 'vendor/canvaskit-services.wasm'] as const,
          ...worldWasmArtifacts.map(
            ([, field, file]) =>
              [field, `public/${canvasKitWorldWasm('graphite', file)}`] as const,
          ),
        ]
      : []),
    ['wasm', `${assets}/canvaskit-${backend}.wasm`],
    ['skottieWasm', `${assets}/canvaskit-${backend}-skottie.wasm`],
    ['gifWasm', `${assets}/canvaskit-${backend}-gif.wasm`],
    ['riveWasm', `${assets}/canvaskit-${backend}-rive.wasm`],
    ['usdWasm', `${assets}/canvaskit-${backend}-usd.wasm`],
    ['pdfWasm', `${assets}/canvaskit-${backend}-pdf.wasm`],
    ['textData', 'vendor/canvaskit-text-data.bin'],
  ] as const
}

// each artifact field's file name in a build delivery (productionArtifacts in
// canvaskit-build-contract.ts).
export function canvasKitDeliveryNames(backend: CanvasKitBackend) {
  const main = backend === 'headless' ? 'canvaskit-headless' : 'canvaskit'
  return {
    javascript: `${main}.js`,
    aotBindings: `${main}.aot.json`,
    servicesJavascript: 'canvaskit-services.mjs',
    servicesWasm: 'canvaskit-services.wasm',
    wasm: `${main}.wasm`,
    skottieWasm: `canvaskit-${backend}-skottie.wasm`,
    gifWasm: `canvaskit-${backend}-gif.wasm`,
    riveWasm: `canvaskit-${backend}-rive.wasm`,
    usdWasm: `canvaskit-${backend}-usd.wasm`,
    pdfWasm: `canvaskit-${backend}-pdf.wasm`,
    ...canvasKitWorldDelivery(backend),
    textData: 'canvaskit-text-data.bin',
  }
}

// the initial linear memory a wasm defines, in bytes.
function initialMemoryBytes(wasm: Uint8Array): number {
  const read = reader(wasm)
  let pos = 8
  while (pos < wasm.length) {
    const id = wasm[pos]
    const [size, body] = read.uint(pos + 1)
    if (id === 5) {
      const [count, limits] = read.uint(body)
      if (count !== 1) throw Error('CanvasKit wasm must define one memory')
      return read.uint(limits + 1)[0] * 65536
    }
    pos = body + size
  }
  throw Error('CanvasKit wasm defines no memory')
}

// artifact(field) names the produced file for one artifact field; it defaults to
// the consumer path, and build-canvaskit.sh points it at its delivery.
export function produceCanvasKitManifest(
  engine: string,
  backend: CanvasKitBackend,
  artifact: (field: string, consumerPath: string) => string = (_, path) =>
    join(engine, path),
): CanvasKitManifest {
  const manifest: CanvasKitManifest = {
    ...canvasKitRevisions(engine, backend),
    nativeSourcesSha256: nativeSourcesSha256(engine),
    skiaSourcesSha256: skiaSourcesSha256(engine),
    ...(backend === 'graphite' ? { directWebGpuSha256: directWebGpuSha256(engine) } : {}),
  }
  for (const [field, recipe] of Object.entries(recipePins))
    manifest[field] = sha(readFileSync(join(engine, 'scripts', recipe)))
  for (const [field, path] of canvasKitArtifactFields(backend)) {
    const data = readFileSync(artifact(field, path))
    manifest[`${field}Sha256`] = sha(data)
    manifest[`${field}Bytes`] = data.length
    if (field === 'javascript' || field === 'wasm')
      manifest[`${field}GzipBytes`] = gzipSync(data).length
    if (field === 'wasm' && backend === 'headless')
      manifest.initialMemoryBytes = initialMemoryBytes(data)
  }
  if (backend === 'graphite') {
    const paths = new Map(canvasKitArtifactFields(backend))
    readCanvasKitAotBindings(
      artifact('javascript', paths.get('javascript')!),
      readFileSync(artifact('wasm', paths.get('wasm')!)),
    )
  }
  return manifest
}

export const canvasKitManifestPath = (engine: string, backend: CanvasKitBackend) =>
  join(engine, `vendor/canvaskit-${backend}.json`)

export function writeCanvasKitManifest(path: string, manifest: CanvasKitManifest) {
  writeFileSync(path, JSON.stringify(manifest, null, 2) + '\n')
}

if (import.meta.main) {
  const engine = resolve(dirname(fileURLToPath(import.meta.url)), '..')
  const [mode, backend, delivery, output] = process.argv.slice(2)
  if (mode === '--write' && !backend) {
    for (const variant of variants.filter(isCanvasKitBackend))
      writeCanvasKitManifest(
        canvasKitManifestPath(engine, variant),
        produceCanvasKitManifest(engine, variant),
      )
  } else if (mode === '--delivery' && isCanvasKitBackend(backend) && delivery && output) {
    const names = canvasKitDeliveryNames(backend)
    writeCanvasKitManifest(
      resolve(output),
      produceCanvasKitManifest(engine, backend, (field) => {
        const name = Object.entries(names).find(([key]) => key === field)?.[1]
        if (!name) throw Error('no delivery name for ' + field)
        return join(resolve(delivery), name)
      }),
    )
  } else {
    throw Error(
      'usage: canvaskit-manifest.ts --write | --delivery <backend> <delivery dir> <manifest path>',
    )
  }
}

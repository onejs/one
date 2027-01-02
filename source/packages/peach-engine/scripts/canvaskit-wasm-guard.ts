// source-protection guards every shipped CanvasKit variant runs on each
// build, per skills/peach-source-protection.md: artifacts match their manifest
// hashes, carry no debug sections or source maps, and reserve a real stack.

import { createHash } from 'node:crypto'
import {
  mkdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
  type BigIntStats,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { graphiteNativeStatsFieldNames } from '../src/graphite-stats-fields.ts'
import { canvasKitPdfSourceData, canvasKitSourceData } from './native-wasm-source-data.ts'

const NATIVE_FILE_HASH_CACHE_PATH = join(
  homedir(),
  '.cache/contrast-tasks/native-artifacts-file-hash-v2.json',
)
const NATIVE_FILE_HASH_CACHE_MAX_ENTRIES = 16_384
const nativeFileHashes = new Map<string, { identity: string; hash: string }>()
let nativeFileHashLoaded = false
let nativeFileHashDirty = false
let nativeFileHashExitHooked = false

function statIdentity(stat: BigIntStats): string {
  return `${stat.dev}:${stat.ino}:${stat.size}:${stat.mtimeNs}:${stat.ctimeNs}`
}

function loadNativeFileHashCache(): void {
  if (nativeFileHashLoaded) return
  nativeFileHashLoaded = true
  if (process.env.CONTRAST_NO_CHECK_CACHE === '1') return
  try {
    const raw: unknown = JSON.parse(readFileSync(NATIVE_FILE_HASH_CACHE_PATH, 'utf8'))
    if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return
    for (const [path, entry] of Object.entries(raw)) {
      if (
        Array.isArray(entry) &&
        entry.length === 2 &&
        typeof entry[0] === 'string' &&
        typeof entry[1] === 'string'
      ) {
        nativeFileHashes.set(path, { identity: entry[0], hash: entry[1] })
      }
    }
  } catch (error) {
    if (
      !(error && typeof error === 'object' && Reflect.get(error, 'code') === 'ENOENT')
    ) {
      rmSync(NATIVE_FILE_HASH_CACHE_PATH, { force: true })
    }
  }
}

function flushNativeFileHashCache(): void {
  if (!nativeFileHashDirty || process.env.CONTRAST_NO_CHECK_CACHE === '1') return
  nativeFileHashDirty = false
  const tmp = `${NATIVE_FILE_HASH_CACHE_PATH}.${process.pid}.${Date.now()}.tmp`
  try {
    mkdirSync(dirname(NATIVE_FILE_HASH_CACHE_PATH), { recursive: true })
    const entries: Record<string, [string, string]> = {}
    for (const [path, entry] of [...nativeFileHashes.entries()].slice(
      -NATIVE_FILE_HASH_CACHE_MAX_ENTRIES,
    )) {
      entries[path] = [entry.identity, entry.hash]
    }
    writeFileSync(tmp, JSON.stringify(entries), 'utf8')
    renameSync(tmp, NATIVE_FILE_HASH_CACHE_PATH)
  } catch {
    rmSync(tmp, { force: true })
  }
}

// blob is the git object of a file git reports unchanged. its bytes are the same in
// every checkout, so the entry is shared by all of them. the size keeps a blob whose
// filter was never applied apart from its checked-out content.
export function cachedFileSha256(
  absolute: string,
  knownStat?: BigIntStats,
  blob?: string,
): string | null {
  const stat = knownStat ?? statSync(absolute, { bigint: true, throwIfNoEntry: false })
  if (!stat?.isFile()) return null
  if (process.env.CONTRAST_NO_CHECK_CACHE === '1') {
    return createHash('sha256').update(readFileSync(absolute)).digest('hex')
  }
  loadNativeFileHashCache()
  const read = statIdentity(stat)
  const key = blob ? `${blob}:${stat.size}` : absolute
  const identity = blob ? '' : read
  const known = nativeFileHashes.get(key)
  if (known?.identity === identity) return known.hash
  const hash = createHash('sha256').update(readFileSync(absolute)).digest('hex')
  const after = statSync(absolute, { bigint: true, throwIfNoEntry: false })
  if (after?.isFile() && statIdentity(after) === read) {
    nativeFileHashes.set(key, { identity, hash })
    nativeFileHashDirty = true
    if (!nativeFileHashExitHooked) {
      nativeFileHashExitHooked = true
      process.once('exit', flushNativeFileHashCache)
    }
  }
  return hash
}

// peach_ck_graphite_stats_fields emits newline-terminated field names in the
// wasm data section; checking the delimiter prevents prefix matches.
export function assertGraphiteStatsFields(wasm: Buffer): void {
  const sections: Buffer[] = []
  if (
    wasm.length >= 8 &&
    wasm.subarray(0, 8).equals(Buffer.from([0, 97, 115, 109, 1, 0, 0, 0]))
  ) {
    let pos = 8
    while (pos < wasm.length) {
      const id = wasm[pos]
      const [size, body] = readWasmU32(wasm, pos + 1)
      const end = body + size
      if (end > wasm.length) break
      if (id === 11) sections.push(wasm.subarray(body, end))
      pos = end
    }
  }
  const haystack = sections.length > 0 ? sections : [wasm]
  const missing = graphiteNativeStatsFieldNames.filter(
    (name) => !haystack.some((slice) => slice.includes(`${name}\n`)),
  )
  if (missing.length > 0) {
    throw new Error(
      `CanvasKit Graphite wasm is missing ${missing.length} of ${graphiteNativeStatsFieldNames.length} native stats fields, so every GraphiteDeviceContext construction would throw: ${missing.join(', ')}`,
    )
  }
}

export const canvasKitTextDataPath = resolve(
  import.meta.dirname,
  '../vendor/canvaskit-text-data.bin',
)

export function assertCanvasKitTextDataBytes(
  label: string,
  manifestPath: string,
  bytes: Uint8Array,
): void {
  const manifest: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
  const expected =
    manifest && typeof manifest === 'object'
      ? Reflect.get(manifest, 'textDataSha256')
      : null
  const length =
    manifest && typeof manifest === 'object'
      ? Reflect.get(manifest, 'textDataBytes')
      : null
  if (typeof expected !== 'string' || !/^[a-f0-9]{64}$/.test(expected))
    throw new Error(`CanvasKit ${label} manifest has no authenticated text data hash`)
  if (typeof length !== 'number' || !Number.isInteger(length) || length <= 0)
    throw new Error(`CanvasKit ${label} manifest has no text data length`)
  const actual = createHash('sha256').update(bytes).digest('hex')
  if (actual !== expected || bytes.byteLength !== length)
    throw new Error(`CanvasKit ${label} dictionary data does not match its manifest`)
}

export function assertCanvasKitTextDataArtifact(
  label: string,
  manifestPath: string,
): void {
  assertCanvasKitTextDataBytes(label, manifestPath, readFileSync(canvasKitTextDataPath))
}

export function verifyArtifactSha256(
  label: string,
  path: string,
  expectedSha256: string,
): void {
  const actualSha256 = createHash('sha256').update(readFileSync(path)).digest('hex')
  if (actualSha256 !== expectedSha256) {
    throw new Error(
      `CanvasKit ${label} artifact hash mismatch for ${path}: expected ${expectedSha256}, received ${actualSha256}`,
    )
  }
}

function readWasmU32(wasm: Buffer, pos: number): [value: number, next: number] {
  let value = 0
  let shift = 0
  for (;;) {
    const byte = wasm[pos]
    if (byte === undefined) throw new Error('truncated wasm section header')
    pos += 1
    value |= (byte & 0x7f) << shift
    if ((byte & 0x80) === 0) return [value, pos]
    shift += 7
  }
}

// upstream runtime ABI and data names stay readable. private engine entry
// points are compiled with short names; never rewrite arbitrary runtime text.
export const canvasKitRuntimeVocabulary = new Set([
  'Peach', // the runtime license notice
  'GraphiteDeviceContext',
  'GraphiteDeviceStats',
  ...graphiteNativeStatsFieldNames,
])

// this diagnostic comes from emsdk's pinned, precompiled libc++abi archive,
// not our compiler inputs. it contains no checkout or build-machine location.
const upstreamRuntimeSourcePaths = new Set([
  '/emsdk/emscripten/system/lib/libcxxabi/src/private_typeinfo.cpp',
])

export type WasmSourceProtectionData = {
  dataStrings?: ReadonlySet<string>
  upstreamSourcePaths?: ReadonlySet<string>
}

export function assertWasmSourceProtection(
  label: string,
  wasm: Buffer,
  data: WasmSourceProtectionData = canvasKitSourceData,
): void {
  if (!wasm.subarray(0, 8).equals(Buffer.from([0, 97, 115, 109, 1, 0, 0, 0])))
    throw new Error(`CanvasKit ${label} wasm is not a wasm module`)
  const violations = new Set<string>()
  let pos = 8
  while (pos < wasm.length) {
    const id = wasm[pos]
    const [size, body] = readWasmU32(wasm, pos + 1)
    const end = body + size
    if (end > wasm.length) throw new Error('truncated wasm section')
    // data holds embind names, assertion locations and runtime strings.
    if (id === 7 || id === 11) {
      const strings =
        wasm
          .subarray(body, end)
          .toString('latin1')
          .match(/[\x20-\x7e]{4,}/g) ?? []
      for (const value of strings) {
        // exact runtime data can resemble vocabulary or a drive path. actual
        // checkout roots remain forbidden, even in a classified data string.
        if (/(?:\/Users\/|\/home\/|\/Volumes\/|\/private\/var\/)/.test(value))
          violations.add(value)
        if (id === 11 && data.dataStrings?.has(value)) continue
        for (const [name] of value.matchAll(/decoder_(?:create|process|destroy)/g))
          violations.add(name)
        for (const [name] of value.matchAll(/\bPeach[A-Za-z0-9_]*/g)) {
          if (!canvasKitRuntimeVocabulary.has(name)) violations.add(name)
        }
        if (
          /(?:\/Users\/|\/home\/|\/private\/var\/|(?:^|[^A-Za-z0-9])[A-Za-z]:(?:\\|\/(?!\/)))/.test(
            value,
          )
        )
          violations.add(value)
        for (const [path] of value.matchAll(
          // a leaked path names a directory; random data can read as `/xy.c`
          /[\\/]?(?:[.\w-]+[\\/])+[\w.-]+\.(?:cpp|cc|cxx|c|h|hpp)(?=$|[^\w.])/g,
        )) {
          if (
            !upstreamRuntimeSourcePaths.has(path) &&
            !data.upstreamSourcePaths?.has(path)
          )
            violations.add(path)
        }
      }
    }
    pos = end
  }
  if (violations.size)
    throw new Error(
      `CanvasKit ${label} wasm exposes release vocabulary: ${[...violations].join(', ')}`,
    )
}

// shipped wasm carries no custom sections: a profiling (--profiling-funcs)
// or -g build adds a `name` section (plus dwarf sections with -g), and
// manifest hashes alone cannot reject one, since whoever rebuilds the wasm
// writes the new hashes. section headers name every custom section, so read
// them instead of trusting the flags that supposedly built the file.
export function assertWasmCustomSections(
  label: string,
  wasm: Buffer,
  expected: readonly string[] = [],
  optionalLast?: string,
): void {
  if (wasm.length < 8 || wasm.subarray(0, 4).toString('binary') !== '\0asm') {
    throw new Error(`CanvasKit ${label} wasm is not a wasm module`)
  }
  let pos = 8
  const custom: string[] = []
  while (pos < wasm.length) {
    const id = wasm[pos]
    if (id === undefined) throw new Error('truncated wasm section header')
    const [size, body] = readWasmU32(wasm, pos + 1)
    if (id === 0) {
      const [nameLength, namePos] = readWasmU32(wasm, body)
      custom.push(wasm.subarray(namePos, namePos + nameLength).toString('utf8'))
    }
    pos = body + size
  }
  const allowed =
    optionalLast && custom.at(-1) === optionalLast
      ? [...expected, optionalLast]
      : expected
  if (
    custom.length !== allowed.length ||
    custom.some((name, index) => name !== allowed[index])
  ) {
    throw new Error(
      `CanvasKit ${label} wasm carries custom sections (${custom.join(', ')}), ` +
        `expected only ${expected.join(', ') || 'no custom sections'}; rebuild the release artifact instead`,
    )
  }
}

// the stack the native paint walk and layout recurse on per view, with Skia
// (SkSL codegen, FreeType, image decoders) running at their leaves. the
// the supported 1000-level paint walk uses about 1.46MB of native frames,
// plus the walk's 128KB reserve. keep the linked stack large enough for it.
const MIN_STACK_BYTES = 2 * 1024 * 1024

// where the linked stack starts, which is also where its statics end and its heap begins
export function wasmStackTop(label: string, wasm: Buffer): number {
  let pos = 8
  let stackTop: number | null = null
  const readConst = (at: number): [value: number, next: number] => {
    if (wasm[at] !== 0x41)
      throw new Error(`CanvasKit ${label} wasm has a non-constant offset`)
    const [value, end] = readWasmU32(wasm, at + 1)
    if (wasm[end] !== 0x0b)
      throw new Error(`CanvasKit ${label} wasm has a non-constant offset`)
    return [value, end + 1]
  }
  while (pos < wasm.length) {
    const id = wasm[pos]
    const [size, body] = readWasmU32(wasm, pos + 1)
    if (id === 6) {
      const [, first] = readWasmU32(wasm, body)
      if (wasm[first] !== 0x7f || wasm[first + 1] !== 1) {
        throw new Error(`CanvasKit ${label} wasm's first global is not the stack pointer`)
      }
      stackTop = readConst(first + 2)[0]
    }
    pos = body + size
  }
  if (stackTop === null) throw new Error(`CanvasKit ${label} wasm has no stack pointer`)
  return stackTop
}

// zeroed statics sit between initialized data and the stack, so the data
// segment cannot establish the stack size. the patches make emscripten emit
// the linker's exact bounds into glue without naming engine functions.
export function assertWasmStackSize(label: string, wasm: Buffer, gluePath: string): void {
  const stackTop = wasmStackTop(label, wasm)
  const glue = readFileSync(gluePath, 'utf8')
  const readBound = (name: 'high' | 'low'): number => {
    const matches = [
      ...glue.matchAll(
        new RegExp(
          `___stack_${name}(?:"\\])?=(\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?)(?=[;,])`,
          'g',
        ),
      ),
    ]
    if (matches.length !== 1) {
      throw new Error(`CanvasKit ${label} glue must emit one __stack_${name} bound`)
    }
    const value = Number(matches[0][1])
    if (!Number.isSafeInteger(value) || value < 0)
      throw new Error(`CanvasKit ${label} glue has an invalid __stack_${name} bound`)
    return value
  }
  const stackHigh = readBound('high')
  const stackLow = readBound('low')
  if (stackHigh !== stackTop) {
    throw new Error(
      `CanvasKit ${label} wasm's stack high is not the initial stack pointer`,
    )
  }
  if (stackHigh - stackLow < MIN_STACK_BYTES) {
    throw new Error(
      `CanvasKit ${label} wasm reserves under ${MIN_STACK_BYTES} bytes of stack ` +
        `(${stackHigh - stackLow} between its bounds); its patch must set -sSTACK_SIZE=2MB`,
    )
  }
}

// committed glue carries no source map: only a trailing sourceMappingURL
// comment counts, since a string literal mentioning it is not a map. match
// the comment forms emscripten emits (//# or //@) inside a tail window that
// covers the comment plus any trailing newline.
export function assertNoGlueSourceMap(label: string, gluePath: string): void {
  const glue = readFileSync(gluePath, 'utf8')
  const tail = glue.slice(-512)
  if (/\/\/[#@]\s*sourceMappingURL=/.test(tail)) {
    throw new Error(
      `CanvasKit ${label} glue ${gluePath} ends with a sourceMappingURL comment; ` +
        `rebuild without source maps instead`,
    )
  }
}

// a single-variant artifact (headless) keeps its hashes at the top of
// its manifest; check both files against them and run the guards above.
export function assertShippedCanvasKitArtifact(
  label: string,
  manifestPath: string,
  javascriptPath: string,
  wasmPath: string,
): void {
  const manifest: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
  for (const [field, path] of [
    ['javascriptSha256', javascriptPath],
    ['wasmSha256', wasmPath],
  ] as const) {
    const expected =
      manifest && typeof manifest === 'object' ? Reflect.get(manifest, field) : null
    if (typeof expected !== 'string' || expected.length === 0) {
      throw new Error(`CanvasKit ${label} manifest ${manifestPath} has no ${field}`)
    }
    verifyArtifactSha256(label, path, expected)
  }
  const wasm = readFileSync(wasmPath)
  assertWasmCustomSections(label, wasm)
  assertWasmSourceProtection(label, wasm)
  assertWasmStackSize(label, wasm, javascriptPath)
  assertNoGlueSourceMap(label, javascriptPath)
}

// paired sides share main's heap/table; GIF, Rive and USD also bind their native
// backend ABI. the pdf side is standalone, on its own memory.
export function assertCanvasKitSideArtifact(
  label: string,
  manifestPath: string,
  wasmPath: string,
  resource: 'skottie' | 'gif' | 'rive' | 'usd' | 'pdf',
): void {
  const manifest: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
  const expected =
    manifest && typeof manifest === 'object'
      ? Reflect.get(manifest, `${resource}WasmSha256`)
      : null
  if (typeof expected !== 'string' || expected.length === 0) {
    throw new Error(`CanvasKit ${label} manifest has no ${resource}WasmSha256`)
  }
  verifyArtifactSha256(`${label} ${resource}`, wasmPath, expected)
  const wasm = readFileSync(wasmPath)
  assertWasmSourceProtection(
    `${label} ${resource}`,
    wasm,
    resource === 'pdf' ? canvasKitPdfSourceData : canvasKitSourceData,
  )
  if (resource === 'pdf') {
    assertWasmCustomSections(`${label} pdf`, wasm, [])
    const exported = WebAssembly.Module.exports(new WebAssembly.Module(wasm))
    if (!exported.some((item) => item.kind === 'memory' && item.name === 'memory'))
      throw new Error(`CanvasKit ${label} pdf must own its memory`)
    return
  }
  assertWasmCustomSections(
    `${label} ${resource}`,
    wasm,
    resource === 'skottie' ? ['dylink.0'] : ['dylink.0', `peach.${resource}`],
  )
  const module = new WebAssembly.Module(wasm)
  if (resource !== 'skottie') {
    const pairing = WebAssembly.Module.customSections(module, `peach.${resource}`)[0]
    if (
      !pairing ||
      !/^[a-f0-9]{64}$/.test(new TextDecoder().decode(new Uint8Array(pairing)))
    )
      throw new Error(
        `CanvasKit ${label} ${resource} has invalid native pairing metadata`,
      )
  }
  const imports = WebAssembly.Module.imports(module)
  const exports = WebAssembly.Module.exports(module)
  if (
    imports.filter((item) => item.kind === 'memory').length !== 1 ||
    imports.filter((item) => item.kind === 'table').length !== 1 ||
    exports.some(
      (item) => item.kind === 'memory' || item.name === 'malloc' || item.name === 'free',
    )
  )
    throw new Error(`CanvasKit ${label} ${resource} must share main's heap and table`)
}

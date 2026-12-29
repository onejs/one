// deterministic packaging and archive composition for the pinned native ICU data.
import assert from 'node:assert/strict'
import {
  existsSync,
  mkdirSync,
  writeFileSync,
  copyFileSync,
  readdirSync,
  realpathSync,
} from 'node:fs'
import { dirname, join, basename, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { deflateSync } from 'node:zlib'
import {
  bytes,
  sha,
  contentSha,
  capture,
  read,
  writeJson,
  recipeSha,
} from './canvaskit-build-utils.ts'
const scripts = dirname(fileURLToPath(import.meta.url))
const PINS: Record<string, [string, number]> = {
  full: ['325a86063d26334c2eabe1743cea073b612540fbf3d8fc2ef0b5708e3763a8c7', 864880],
  core: ['c2a84b3c9926ea2df60a69645c07adcdc26ec96e7929547891e718b136337282', 337776],
  dict: ['3e1c914d04e1cf4d40749b495c97e5a12079d9f8017d3b49a5451c98a1c71723', 527248],
}
const DICTIONARIES = ['burmese', 'khmer', 'lao', 'thai'].map(
  (name) => 'icudt78l/brkitr/' + name + 'dict.dict',
)
function entries(data: Buffer): [number, [string, Buffer][]] {
  const header = data.readUInt16LE(0)
  assert(data.subarray(2, 4).equals(Buffer.from([218, 39])))
  assert(data.subarray(8, 12).equals(Buffer.from([0, 0, 2, 0])))
  assert.equal(data.subarray(12, 16).toString(), 'CmnD')
  assert(data.subarray(16, 20).equals(Buffer.from([1, 0, 0, 0])))
  const count = data.readUInt32LE(header),
    result: [string, Buffer][] = []
  for (let i = 0; i < count; i++) {
    const no = data.readUInt32LE(header + 4 + i * 8),
      offset = data.readUInt32LE(header + 8 + i * 8)
    const end =
      i + 1 < count ? header + data.readUInt32LE(header + 8 + (i + 1) * 8) : data.length
    const name = data
      .subarray(header + no, data.indexOf(0, header + no))
      .toString('ascii')
    assert(header + offset < end && end <= data.length && (header + offset) % 16 === 0)
    assert.equal((end - header - offset) % 16, 0)
    result.push([name, data.subarray(header + offset, end)])
  }
  assert.deepEqual(
    result.map(([name]) => name),
    [...new Set(result.map(([name]) => name))].sort(),
  )
  return [header, result]
}

function pack(header: Buffer, selected: [string, Buffer][]) {
  const table = Buffer.alloc(4 + selected.length * 8)
  table.writeUInt32LE(selected.length)
  const chunks: Buffer[] = [table]
  let length = table.length
  for (const [i, [name]] of selected.entries()) {
    table.writeUInt32LE(length, 4 + i * 8)
    const encoded = Buffer.from(name + '\0', 'ascii')
    chunks.push(encoded)
    length += encoded.length
  }
  const padding = Buffer.alloc((16 - ((header.length + length) % 16)) % 16)
  chunks.push(padding)
  length += padding.length
  for (const [i, [, payload]] of selected.entries()) {
    table.writeUInt32LE(length, 8 + i * 8)
    chunks.push(payload)
    length += payload.length
  }
  return Buffer.concat([header, ...chunks])
}

export function packIOSICUData(data: Buffer) {
  const [header, original] = entries(data)
  const target = /^icudt(\d+)l\//.exec(original[0]?.[0] ?? '')?.[1]
  assert(target, 'unknown ICU data version')
  const symbol = 'icudt' + target + '_dat'
  const selected = original.map(([name, payload], i): [string, Buffer] => {
    // keep the hot segmentation tables mmap-backed; icu doesn't provide a length for the last item.
    if (i === original.length - 1 || /\.(?:icu|nrm|brk)$/.test(name))
      return [name, payload]
    const compressed = deflateSync(payload, { level: 9 })
    const length = Math.ceil((8 + compressed.length) / 16) * 16
    if (length >= payload.length) return [name, payload]
    const packed = Buffer.alloc(length)
    packed.write('pICU', 'ascii')
    packed.writeUInt32LE(payload.length, 4)
    compressed.copy(packed, 8)
    return [name, packed]
  })
  return { bytes: pack(data.subarray(0, header), selected), symbol }
}

export function split(full: Buffer, area: string): Record<string, Buffer> {
  assert.deepEqual([sha(full), full.length], PINS.full, 'unexpected pinned ICU package')
  const [header, original] = entries(full)
  assert.equal(original.length, 20)
  const dictionaries = original.filter(([name]) => DICTIONARIES.includes(name))
  assert.deepEqual(
    dictionaries.map(([name]) => name),
    DICTIONARIES,
  )
  assert(
    !original.some(([name]) => name.endsWith('.dict') && !DICTIONARIES.includes(name)),
  )
  const core = original.filter(([name]) => !DICTIONARIES.includes(name))
  assert.equal(core.length, 16)
  const result: Record<string, Buffer> = { full }
  for (const [kind, selected] of [
    ['core', core],
    ['dict', dictionaries],
  ] satisfies [string, [string, Buffer][]][]) {
    const packed = pack(full.subarray(0, header), selected)
    assert.deepEqual([sha(packed), packed.length], PINS[kind], kind)
    assert.deepEqual(entries(packed)[1], selected, 'payload spans changed')
    result[kind] = packed
  }
  mkdirSync(area, { recursive: true })
  for (const [kind, data] of Object.entries(result))
    writeFileSync(join(area, kind + '.dat'), data)
  const data = result.dict,
    first = header + data.readUInt32LE(header + 8)
  writeFileSync(
    join(area, 'icu-dictionary-package.h'),
    '#pragma once\n#include <cstdint>\n' +
      'constexpr int32_t peach_dictionary_length = ' +
      data.length +
      ';\n' +
      'constexpr uint8_t peach_dictionary_sha256[] = {' +
      [...Buffer.from(PINS.dict[0], 'hex')].join(',') +
      '};\n' +
      'constexpr uint8_t peach_dictionary_prefix[] = {' +
      [...data.subarray(0, first)].join(',') +
      '};\n',
  )
  writeJson(join(area, 'icu-package.json'), {
    packages: Object.fromEntries(
      Object.entries(result).map(([kind, data]) => [
        kind,
        { sha256: sha(data), raw: data.length, entries: entries(data)[1].length },
      ]),
    ),
    entries: original.map(([name, payload]) => ({
      name,
      bytes: payload.length,
      sha256: sha(payload),
      package: DICTIONARIES.includes(name) ? 'dict' : 'core',
    })),
  })
  return result
}
export function compose(
  skia: string,
  out: string,
  area: string,
  emcc: string,
  ar: string,
  flags: string[],
  run: (args: string[], cwd?: string) => void,
  fullControl = false,
): [string, string] {
  const native = join(scripts, '../native/text-data')
  const common = join(skia, 'third_party/externals/icu/source/common')
  const nativeFlags = [
    ...flags,
    '-I' + common,
    '-I' + join(skia, 'third_party/externals/icu/source/i18n'),
    '-I' + native,
    '-DU_DISABLE_RENAMING=1',
    '-DU_STATIC_IMPLEMENTATION',
    ...(fullControl ? ['-DPEACH_ICU_FULL_CONTROL=1'] : []),
  ]
  const archive = join(area, 'libskunicode_icu.a')
  const icuDataObject = join(area, 'icu-data.o')
  const sourceArchive = join(out, basename(archive))
  const sourceArchiveSha = contentSha(sourceArchive)
  const icuDatPath = join(skia, 'third_party/externals/icu/flutter/icudtl.dat')
  const icuDatSha = contentSha(icuDatPath)
  const nativeInputs = Object.fromEntries(
    readdirSync(native)
      .sort()
      .map((p) => [p, contentSha(join(native, p))]),
  )
  const textRecipeSha = contentSha(fileURLToPath(import.meta.url))
  const rbbiSha = contentSha(join(common, 'rbbi.cpp'))
  const cachePath = join(area, 'text-data-cache.json')
  const cacheKey = sha(
    JSON.stringify({
      sourceArchiveSha,
      icuDatSha,
      fullControl,
      recipe: recipeSha(emcc, ['canvaskit-text-data.ts', 'canvaskit-build-utils.ts']),
      nativeFlags,
      nativeInputs,
      rbbiSha,
    }),
  )
  if (existsSync(cachePath)) {
    const cached: { key?: string; outputs?: Record<string, string> } = JSON.parse(
      read(cachePath),
    )
    if (
      cached.key === cacheKey &&
      cached.outputs &&
      Object.entries(cached.outputs).every(
        ([name, digest]) => contentSha(join(area, name)) === digest,
      )
    ) {
      return [archive, icuDataObject]
    }
  }
  const packages = split(bytes(icuDatPath), area)
  run([emcc, ...nativeFlags, '-c', join(native, 'icu-data.cpp'), '-o', icuDataObject])
  const data = packages[fullControl ? 'full' : 'core'],
    source = join(area, 'icu-package.cpp')
  const words = Array.from({ length: data.length / 4 }, (_, i) =>
    data.readUInt32LE(i * 4),
  )
  writeFileSync(
    source,
    '#include <cstdint>\nextern "C" { alignas(16) extern const uint32_t icudt78_dat[] = {' +
      words.join(',') +
      '}; }\n',
  )
  run([emcc, '-c', '-O3', '-fPIC', source, '-o', join(area, 'libicu.icudtl_dat.o')])
  copyFileSync(sourceArchive, archive)
  const members = capture([ar, 't', archive]).trim().split('\n')
  assert.equal(members.filter((m) => m === 'libicu.icudtl_dat.o').length, 1)
  run([ar, 'd', archive, 'libicu.icudtl_dat.o'])
  run([ar, 'r', archive, join(area, 'libicu.icudtl_dat.o')])
  writeJson(join(area, 'icu-composition.json'), {
    fullControl,
    sourceArchiveSha256: sourceArchiveSha,
    archiveSha256: sha(bytes(archive)),
    nativeInputs,
    recipeSha256: textRecipeSha,
    generatedSignatureSha256: sha(bytes(join(area, 'icu-dictionary-package.h'))),
    replacementMembers: ['libicu.icudtl_dat.o'],
    rbbiSourceSha256: rbbiSha,
  })
  const trackedOutputs = [
    'libskunicode_icu.a',
    'icu-data.o',
    'dict.dat',
    'icu-dictionary-package.h',
    'icu-composition.json',
    'icu-package.json',
  ]
  writeJson(cachePath, {
    key: cacheKey,
    outputs: Object.fromEntries(
      trackedOutputs.map((name) => [name, sha(bytes(join(area, name)))]),
    ),
  })
  return [archive, icuDataObject]
}
if (
  process.argv[1] &&
  existsSync(process.argv[1]) &&
  realpathSync(process.argv[1]) === fileURLToPath(import.meta.url)
)
  split(bytes(process.argv[2]), resolve(process.argv[3]))

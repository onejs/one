import {
  chmodSync,
  closeSync,
  fstatSync,
  mkdirSync,
  openSync,
  writeFileSync,
  writeSync,
} from 'node:fs'
import { dirname, resolve, sep } from 'node:path'
import { inflateRawSync } from 'node:zlib'
import { readFileRange } from '../../../one-native-engine/src/fileRange'
import {
  forwardSlashEntryNames,
  readZipDirectory,
  type ZipDirectory,
  type ZipEntry,
  zipEntryData,
} from '../../../one-v3/src/zip'

export type ZipArchive = {
  readonly label: string
  readonly directory: ZipDirectory
  readonly entries: ReadonlyMap<string, ZipEntry>
}

export function openZip(bytes: ZipDirectory['bytes'], label: string): ZipArchive {
  const directory = readZipDirectory(bytes)
  return {
    label,
    directory,
    entries: new Map(directory.entries.map((entry) => [entry.name, entry])),
  }
}

function openZipFile(file: string, mode: 'r' | 'r+') {
  const fd = openSync(file, mode)
  try {
    const archive = openZip(
      {
        length: fstatSync(fd).size,
        subarray: (start, end) => readFileRange(fd, start, end - start, file),
      },
      file,
    )
    return { ...archive, fd, [Symbol.dispose]: () => closeSync(fd) }
  } catch (error) {
    closeSync(fd)
    throw error
  }
}

export function readZipFile(file: string) {
  return openZipFile(file, 'r')
}

export function zipEntryNames({ entries }: ZipArchive) {
  return [...entries.keys()]
}

export function readZipEntry({ label, directory, entries }: ZipArchive, name: string) {
  const entry = entries.get(name)
  if (!entry) throw new Error(`${label} holds no ${name}`)
  if (entry.encrypted || entry.method === 'unsupported')
    throw new Error(`${label} encrypts ${name} or compresses it in a way One cannot read`)
  const packed = zipEntryData(directory, entry)
  const data =
    entry.method === 'stored'
      ? Buffer.from(packed.buffer, packed.byteOffset, packed.byteLength)
      : inflateRawSync(packed)
  if (data.length !== entry.size || Bun.hash.crc32(data) !== entry.crc)
    throw new Error(`${label} holds a damaged ${name}`)
  return data
}

// writes the named entries, every entry by default, below the folder, keeping the Unix
// permissions an archive made on Unix records
export function extractZip(
  archive: ZipArchive,
  folder: string,
  names: Iterable<string> = archive.entries.keys(),
) {
  const root = resolve(folder)
  for (const name of names) {
    const target = resolve(root, name)
    if (!target.startsWith(root + sep))
      throw new Error(`${archive.label} names a path outside its folder: ${name}`)
    if (name.endsWith('/')) {
      mkdirSync(target, { recursive: true })
      continue
    }
    mkdirSync(dirname(target), { recursive: true })
    writeFileSync(target, readZipEntry(archive, name))
    const permissions = (archive.entries.get(name)?.unixMode ?? 0) & 0o777
    if (permissions && process.platform !== 'win32') chmodSync(target, permissions)
  }
}

// aapt2 on Windows writes an assets folder's nested files as assets/fonts\a.ttf, a name Android never finds
export function writeForwardSlashEntryNames(file: string) {
  using archive = openZipFile(file, 'r+')
  for (const { bytes, local, central } of forwardSlashEntryNames(archive.directory)) {
    for (const offset of [local, central])
      if (writeSync(archive.fd, bytes, 0, bytes.length, offset) !== bytes.length)
        throw new Error(`Could not update ZIP entry name in ${file}`)
  }
}

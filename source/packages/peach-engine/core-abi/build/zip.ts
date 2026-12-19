import { chmodSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname, resolve, sep } from 'node:path'
import { inflateRawSync } from 'node:zlib'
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

export function openZip(bytes: Uint8Array, label: string): ZipArchive {
  const directory = readZipDirectory(bytes)
  return {
    label,
    directory,
    entries: new Map(directory.entries.map((entry) => [entry.name, entry])),
  }
}

export function readZipFile(file: string) {
  return openZip(readFileSync(file), file)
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
  const bytes = readFileSync(file)
  if (forwardSlashEntryNames(bytes)) writeFileSync(file, bytes)
}

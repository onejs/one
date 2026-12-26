// the ZIP layout of APPNOTE.TXT (https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT)
// for archives under 4 GiB, which is every archive One reads

const END = 0x06054b50
const CENTRAL = 0x02014b50
const LOCAL = 0x04034b50
const UNIX_HOST = 3
const BACKSLASH = 0x5c
const SLASH = 0x2f

export type ZipEntry = {
  readonly name: string
  readonly nameLength: number
  readonly method: 'stored' | 'deflated' | 'unsupported'
  readonly encrypted: boolean
  readonly crc: number
  readonly packedSize: number
  readonly size: number
  readonly localHeader: number
  readonly centralHeader: number
  readonly unixMode: number | undefined
}

export type ZipDirectory = {
  readonly bytes: {
    readonly length: number
    subarray(start: number, end: number): Uint8Array
  }
  readonly directoryOffset: number
  readonly entries: readonly ZipEntry[]
}

const viewOf = (bytes: Uint8Array) =>
  new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)

export function readZipDirectory(bytes: ZipDirectory['bytes']): ZipDirectory {
  const start = Math.max(0, bytes.length - 22 - 0xffff)
  const tail = viewOf(bytes.subarray(start, bytes.length))
  let end = tail.byteLength - 22
  while (
    end >= 0 &&
    (tail.getUint32(end, true) !== END ||
      end + 22 + tail.getUint16(end + 20, true) !== tail.byteLength)
  )
    end--
  if (end < 0) throw new Error('not a zip archive')
  const count = tail.getUint16(end + 10, true)
  const directorySize = tail.getUint32(end + 12, true)
  const directoryOffset = tail.getUint32(end + 16, true)
  if (count === 0xffff || directorySize === 0xffffffff || directoryOffset === 0xffffffff)
    throw new Error('zip64 archives are not supported')
  const directoryEnd = directoryOffset + directorySize
  if (directoryEnd > start + end) throw new Error('broken zip directory')
  const directory = bytes.subarray(directoryOffset, directoryEnd)
  const view = viewOf(directory)
  const names = new TextDecoder()
  const entries: ZipEntry[] = []
  let at = 0
  for (let index = 0; index < count; index++) {
    if (at + 46 > directorySize || view.getUint32(at, true) !== CENTRAL)
      throw new Error('broken zip directory')
    const nameLength = view.getUint16(at + 28, true)
    const skip =
      nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true)
    if (at + 46 + skip > directorySize) throw new Error('broken zip directory')
    const method = view.getUint16(at + 10, true)
    entries.push({
      name: names.decode(directory.subarray(at + 46, at + 46 + nameLength)),
      nameLength,
      method: method === 0 ? 'stored' : method === 8 ? 'deflated' : 'unsupported',
      encrypted: (view.getUint16(at + 8, true) & 1) !== 0,
      crc: view.getUint32(at + 16, true),
      packedSize: view.getUint32(at + 20, true),
      size: view.getUint32(at + 24, true),
      localHeader: view.getUint32(at + 42, true),
      centralHeader: directoryOffset + at,
      unixMode:
        view.getUint8(at + 5) === UNIX_HOST
          ? view.getUint32(at + 38, true) >>> 16
          : undefined,
    })
    at += 46 + skip
  }
  return { bytes, directoryOffset, entries }
}

function localEntryHeader(
  { bytes, directoryOffset }: ZipDirectory,
  { localHeader, name }: ZipEntry,
) {
  if (localHeader + 30 > directoryOffset) throw new Error(`broken zip entry ${name}`)
  const header = viewOf(bytes.subarray(localHeader, localHeader + 30))
  if (header.getUint32(0, true) !== LOCAL) throw new Error(`broken zip entry ${name}`)
  return header
}

// validate both copies before changing any names. separators occupy one byte.
export function forwardSlashEntryNames(directory: ZipDirectory) {
  const edits: { bytes: Uint8Array; local: number; central: number }[] = []
  for (const entry of directory.entries) {
    if (!entry.name.includes('\\')) continue
    const local = entry.localHeader + 30
    const central = entry.centralHeader + 46
    const length = localEntryHeader(directory, entry).getUint16(26, true)
    if (length !== entry.nameLength || local + length > directory.directoryOffset)
      throw new Error(`broken zip entry ${entry.name}`)
    const bytes = new Uint8Array(directory.bytes.subarray(central, central + length))
    for (let i = 0; i < length; i++) if (bytes[i] === BACKSLASH) bytes[i] = SLASH
    edits.push({ bytes, local, central })
  }
  return edits
}

// an entry's stored or deflated bytes, where its local header places them
export function zipEntryData(directory: ZipDirectory, entry: ZipEntry): Uint8Array {
  const { bytes, directoryOffset } = directory
  const { name, method, packedSize, size, localHeader } = entry
  const view = localEntryHeader(directory, entry)
  const start = localHeader + 30 + view.getUint16(26, true) + view.getUint16(28, true)
  if (
    start + packedSize > directoryOffset ||
    (method === 'stored' && packedSize !== size)
  )
    throw new Error(`broken zip entry ${name}`)
  return bytes.subarray(start, start + packedSize)
}

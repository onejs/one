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
  readonly bytes: Uint8Array
  readonly directoryOffset: number
  readonly entries: readonly ZipEntry[]
}

const viewOf = (bytes: Uint8Array) =>
  new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)

export function readZipDirectory(bytes: Uint8Array): ZipDirectory {
  const view = viewOf(bytes)
  const names = new TextDecoder()
  let end = bytes.length - 22
  const earliestEnd = Math.max(0, end - 0xffff)
  while (
    end >= earliestEnd &&
    (view.getUint32(end, true) !== END ||
      end + 22 + view.getUint16(end + 20, true) !== bytes.length)
  )
    end--
  if (end < earliestEnd) throw new Error('not a zip archive')
  const count = view.getUint16(end + 10, true)
  const directorySize = view.getUint32(end + 12, true)
  const directoryOffset = view.getUint32(end + 16, true)
  if (count === 0xffff || directorySize === 0xffffffff || directoryOffset === 0xffffffff)
    throw new Error('zip64 archives are not supported')
  const directoryEnd = directoryOffset + directorySize
  if (directoryEnd > end) throw new Error('broken zip directory')
  const entries: ZipEntry[] = []
  let at = directoryOffset
  for (let index = 0; index < count; index++) {
    if (at + 46 > directoryEnd || view.getUint32(at, true) !== CENTRAL)
      throw new Error('broken zip directory')
    const nameLength = view.getUint16(at + 28, true)
    const skip =
      nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true)
    if (at + 46 + skip > directoryEnd) throw new Error('broken zip directory')
    const method = view.getUint16(at + 10, true)
    entries.push({
      name: names.decode(bytes.subarray(at + 46, at + 46 + nameLength)),
      method: method === 0 ? 'stored' : method === 8 ? 'deflated' : 'unsupported',
      encrypted: (view.getUint16(at + 8, true) & 1) !== 0,
      crc: view.getUint32(at + 16, true),
      packedSize: view.getUint32(at + 20, true),
      size: view.getUint32(at + 24, true),
      localHeader: view.getUint32(at + 42, true),
      centralHeader: at,
      unixMode:
        view.getUint8(at + 5) === UNIX_HOST
          ? view.getUint32(at + 38, true) >>> 16
          : undefined,
    })
    at += 46 + skip
  }
  return { bytes, directoryOffset, entries }
}

// the ZIP format separates the folders of an entry's name with `/`: each `\` becomes one, in place in both
// copies of the name, which keep their length; the count of entries renamed
export function forwardSlashEntryNames(bytes: Uint8Array) {
  const view = viewOf(bytes)
  const renamed = readZipDirectory(bytes).entries.filter(({ name }) =>
    name.includes('\\'),
  )
  for (const { name, localHeader, centralHeader } of renamed) {
    if (view.getUint32(localHeader, true) !== LOCAL)
      throw new Error(`broken zip entry ${name}`)
    for (const [start, length] of [
      [centralHeader + 46, view.getUint16(centralHeader + 28, true)],
      [localHeader + 30, view.getUint16(localHeader + 26, true)],
    ] as const)
      for (let index = start; index < start + length; index++)
        if (bytes[index] === BACKSLASH) bytes[index] = SLASH
  }
  return renamed.length
}

// an entry's stored or deflated bytes, where its local header places them
export function zipEntryData(
  { bytes, directoryOffset }: ZipDirectory,
  { name, method, packedSize, size, localHeader }: ZipEntry,
): Uint8Array {
  const view = viewOf(bytes)
  if (localHeader + 30 > directoryOffset || view.getUint32(localHeader, true) !== LOCAL)
    throw new Error(`broken zip entry ${name}`)
  const start =
    localHeader +
    30 +
    view.getUint16(localHeader + 26, true) +
    view.getUint16(localHeader + 28, true)
  if (
    start + packedSize > directoryOffset ||
    (method === 'stored' && packedSize !== size)
  )
    throw new Error(`broken zip entry ${name}`)
  return bytes.subarray(start, start + packedSize)
}

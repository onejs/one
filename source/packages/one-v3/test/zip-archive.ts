import { deflateRawSync } from 'node:zlib'

export type TestZipEntry = {
  readonly name: string
  readonly data: string
  readonly deflated?: boolean
  readonly unixMode?: number
  readonly crc?: number
}

const LOCAL = 0x04034b50
const CENTRAL = 0x02014b50
const END = 0x06054b50

// a ZIP archive of the given entries, laid out as APPNOTE.TXT describes
export function zipTestArchive(entries: readonly TestZipEntry[]): Uint8Array {
  const encoder = new TextEncoder()
  const locals: Uint8Array[] = []
  const centrals: Uint8Array[] = []
  let offset = 0
  for (const { name, data, deflated = false, unixMode, crc } of entries) {
    const bytes = encoder.encode(data)
    const packed = deflated ? deflateRawSync(bytes) : bytes
    const nameBytes = encoder.encode(name)
    const checksum = crc ?? Bun.hash.crc32(bytes)
    const method = deflated ? 8 : 0

    const local = new Uint8Array(30 + nameBytes.length + packed.length)
    const localView = new DataView(local.buffer)
    localView.setUint32(0, LOCAL, true)
    localView.setUint16(4, 20, true)
    localView.setUint16(8, method, true)
    localView.setUint32(14, checksum, true)
    localView.setUint32(18, packed.length, true)
    localView.setUint32(22, bytes.length, true)
    localView.setUint16(26, nameBytes.length, true)
    local.set(nameBytes, 30)
    local.set(packed, 30 + nameBytes.length)

    const central = new Uint8Array(46 + nameBytes.length)
    const centralView = new DataView(central.buffer)
    centralView.setUint32(0, CENTRAL, true)
    centralView.setUint8(4, 20)
    centralView.setUint8(5, unixMode === undefined ? 0 : 3)
    centralView.setUint16(6, 20, true)
    centralView.setUint16(10, method, true)
    centralView.setUint32(16, checksum, true)
    centralView.setUint32(20, packed.length, true)
    centralView.setUint32(24, bytes.length, true)
    centralView.setUint16(28, nameBytes.length, true)
    centralView.setUint32(38, (unixMode ?? 0) * 0x10000, true)
    centralView.setUint32(42, offset, true)
    central.set(nameBytes, 46)

    locals.push(local)
    centrals.push(central)
    offset += local.length
  }
  const end = new Uint8Array(22)
  const endView = new DataView(end.buffer)
  endView.setUint32(0, END, true)
  endView.setUint16(8, entries.length, true)
  endView.setUint16(10, entries.length, true)
  endView.setUint32(
    12,
    centrals.reduce((size, central) => size + central.length, 0),
    true,
  )
  endView.setUint32(16, offset, true)
  return Buffer.concat([...locals, ...centrals, end])
}

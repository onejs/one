import { parsePlistSource } from 'peachsim/plist'
import { isBinaryPlist, readBinaryPlist } from './binary-plist'

export interface ParseBinaryPlistOptions {
  strict?: boolean
  onInteger?: (value: bigint) => unknown
  onReal?: (value: number) => unknown
}

function defaultInteger(value: bigint): number | bigint {
  return value >= BigInt(Number.MIN_SAFE_INTEGER) &&
    value <= BigInt(Number.MAX_SAFE_INTEGER)
    ? Number(value)
    : value
}

export function parseBinaryPlist(
  source: Uint8Array,
  options: ParseBinaryPlistOptions = {},
): unknown {
  return readBinaryPlist<unknown>(source, {
    onInteger: options.onInteger ?? defaultInteger,
    onReal: options.onReal,
    onData: (bytes) => Buffer.from(bytes.buffer, bytes.byteOffset, bytes.length),
    onUID: options.strict ? undefined : (UID) => ({ UID }),
    nullValue: options.strict ? undefined : null,
  })
}

export function parsePlistBytes(
  source: Uint8Array,
  parseXml: (source: string) => unknown = parsePlistSource,
): unknown {
  const bytes = Buffer.from(source)
  return isBinaryPlist(bytes) ? parseBinaryPlist(bytes) : parseXml(bytes.toString('utf8'))
}

// what the binary writer takes; an undefined dictionary member is left out
export class BinaryPlistReal {
  constructor(readonly value: number) {}
}

export type BinaryPlistValue =
  | string
  | number
  | boolean
  | Buffer
  | BinaryPlistReal
  | readonly BinaryPlistValue[]
  | BinaryPlistDictionary
export type BinaryPlistDictionary = { [key: string]: BinaryPlistValue | undefined }

const isList = (value: BinaryPlistValue): value is readonly BinaryPlistValue[] =>
  Array.isArray(value)

const isUid = (value: BinaryPlistValue): value is { CF$UID: number } =>
  typeof value === 'object' &&
  !isList(value) &&
  !Buffer.isBuffer(value) &&
  !(value instanceof BinaryPlistReal) &&
  Object.keys(value).length === 1 &&
  typeof value['CF$UID'] === 'number'

// writes Apple's bplist00, where a { CF$UID } dictionary is an archive uid as in the xml form
export function buildBinaryPlist(top: BinaryPlistValue): Buffer {
  type Node = { value: BinaryPlistValue; refs: number[] }
  const nodes: Node[] = []
  const visit = (value: BinaryPlistValue): number => {
    const node: Node = { value, refs: [] }
    const index = nodes.push(node) - 1
    if (isList(value)) node.refs = value.map(visit)
    else if (
      typeof value === 'object' &&
      !Buffer.isBuffer(value) &&
      !(value instanceof BinaryPlistReal) &&
      !isUid(value)
    ) {
      const keys = Object.keys(value).filter((key) => value[key] !== undefined)
      node.refs = [...keys.map(visit), ...keys.map((key) => visit(value[key]!))]
    }
    return index
  }
  visit(top)
  const width = (count: number) => (count < 0x100 ? 1 : count < 0x10000 ? 2 : 4)
  const unsigned = (value: number, size: number) => {
    const bytes = Buffer.alloc(size)
    bytes.writeUIntBE(value, 0, size)
    return bytes
  }
  const integer = (value: number) => {
    if (value < 0 || value >= 0x100000000) {
      const bytes = Buffer.alloc(9)
      bytes[0] = 0x13
      bytes.writeBigInt64BE(BigInt(value), 1)
      return bytes
    }
    const size = width(value)
    return Buffer.concat([Buffer.from([0x10 | Math.log2(size)]), unsigned(value, size)])
  }
  const marker = (high: number, count: number) =>
    count < 15
      ? Buffer.from([high | count])
      : Buffer.concat([Buffer.from([high | 15]), integer(count)])
  const refSize = width(nodes.length)
  const chunks: Buffer[] = [Buffer.from('bplist00')]
  const offsets: number[] = []
  let offset = 8
  for (const { value, refs } of nodes) {
    let bytes: Buffer
    if (typeof value === 'string') {
      bytes =
        Buffer.byteLength(value) === value.length
          ? Buffer.concat([marker(0x50, value.length), Buffer.from(value, 'ascii')])
          : Buffer.concat([
              marker(0x60, value.length),
              Buffer.from(value, 'utf16le').swap16(),
            ])
    } else if (typeof value === 'number' || value instanceof BinaryPlistReal) {
      if (typeof value === 'number' && Number.isInteger(value)) bytes = integer(value)
      else {
        bytes = Buffer.alloc(9)
        bytes[0] = 0x23
        bytes.writeDoubleBE(typeof value === 'number' ? value : value.value, 1)
      }
    } else if (typeof value === 'boolean') bytes = Buffer.from([value ? 0x09 : 0x08])
    else if (Buffer.isBuffer(value))
      bytes = Buffer.concat([marker(0x40, value.length), value])
    else if (isUid(value)) {
      const size = width(value['CF$UID'])
      bytes = Buffer.concat([
        Buffer.from([0x80 | (size - 1)]),
        unsigned(value['CF$UID'], size),
      ])
    } else {
      const table = Buffer.concat(refs.map((ref) => unsigned(ref, refSize)))
      bytes = Buffer.concat([
        marker(
          isList(value) ? 0xa0 : 0xd0,
          isList(value) ? refs.length : refs.length / 2,
        ),
        table,
      ])
    }
    offsets.push(offset)
    chunks.push(bytes)
    offset += bytes.length
  }
  const offsetSize = width(offset)
  const trailer = Buffer.alloc(32)
  trailer[6] = offsetSize
  trailer[7] = refSize
  trailer.writeBigUInt64BE(BigInt(nodes.length), 8)
  trailer.writeBigUInt64BE(0n, 16)
  trailer.writeBigUInt64BE(BigInt(offset), 24)
  return Buffer.concat([
    ...chunks,
    ...offsets.map((at) => unsigned(at, offsetSize)),
    trailer,
  ])
}

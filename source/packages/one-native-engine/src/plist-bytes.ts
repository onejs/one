import assert from 'node:assert/strict'
import { parsePlistSource } from 'peachsim/plist'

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
  const bytes = Buffer.isBuffer(source) ? source : Buffer.from(source)
  assert(bytes.length >= 40, 'binary plist is too short')
  assert(bytes.toString('ascii', 0, 8) === 'bplist00', 'invalid binary plist header')
  const trailer = bytes.length - 32
  const offsetWidth = bytes[trailer + 6]!
  const refWidth = bytes[trailer + 7]!
  assert(offsetWidth > 0 && offsetWidth <= 8 && refWidth > 0 && refWidth <= 8)
  const count = Number(bytes.readBigUInt64BE(trailer + 8))
  const root = Number(bytes.readBigUInt64BE(trailer + 16))
  const table = Number(bytes.readBigUInt64BE(trailer + 24))
  assert(
    table >= 8 &&
      table < trailer &&
      count > 0 &&
      count <= (trailer - table) / offsetWidth,
  )
  const unsigned = (at: number, width: number): bigint => {
    assert(at >= 8 && at + width <= trailer)
    let result = 0n
    for (let i = at; i < at + width; i++) result = result * 256n + BigInt(bytes[i]!)
    return result
  }
  const cache = new Map<number, unknown>()
  const visiting = new Set<number>()
  const visit = (ref: number): unknown => {
    assert(ref >= 0 && ref < count && !visiting.has(ref))
    if (cache.has(ref)) return cache.get(ref)
    visiting.add(ref)
    const at = Number(unsigned(table + ref * offsetWidth, offsetWidth))
    assert(at >= 8 && at < table)
    const marker = bytes[at]!
    const type = marker >> 4
    let length = marker & 15
    let data = at + 1
    if (length === 15 && [4, 5, 6, 7, 10, 12, 13].includes(type)) {
      assert(data < table && bytes[data]! >> 4 === 1)
      const width = 2 ** (bytes[data]! & 15)
      assert(width <= 8 && data + 1 + width <= table)
      length = Number(unsigned(data + 1, width))
      data += 1 + width
    }
    const end = (size: number): number => {
      assert(Number.isSafeInteger(size) && data + size <= table)
      return data + size
    }
    const references = (total: number): unknown[] => {
      end(total * refWidth)
      return Array.from({ length: total }, (_, i) =>
        visit(Number(unsigned(data + i * refWidth, refWidth))),
      )
    }
    let value: unknown
    switch (type) {
      case 0:
        if (!options.strict && marker === 0) {
          value = null
          break
        }
        assert(marker === 8 || marker === 9)
        value = marker === 9
        break
      case 1: {
        const size = 2 ** length
        assert(size <= 16)
        end(size)
        const raw = unsigned(data, size)
        const signed = size >= 8 ? BigInt.asIntN(size * 8, raw) : raw
        value = options.onInteger ? options.onInteger(signed) : defaultInteger(signed)
        break
      }
      case 2: {
        assert(length === 2 || length === 3)
        end(2 ** length)
        const real = length === 2 ? bytes.readFloatBE(data) : bytes.readDoubleBE(data)
        value = options.onReal ? options.onReal(real) : real
        break
      }
      case 3:
        assert(length === 3)
        end(8)
        value = new Date(Date.UTC(2001, 0, 1) + bytes.readDoubleBE(data) * 1000)
        break
      case 4:
        value = bytes.subarray(data, end(length))
        break
      case 5:
        value = bytes.toString('ascii', data, end(length))
        break
      case 6:
        value = Buffer.from(bytes.subarray(data, end(length * 2)))
          .swap16()
          .toString('utf16le')
        break
      case 7:
        value = bytes.toString('utf8', data, end(length))
        break
      case 8: {
        if (options.strict) throw new Error(`unsupported binary plist type ${type}`)
        const size = length + 1
        assert(size >= 1 && size <= 8)
        end(size)
        value = { UID: Number(unsigned(data, size)) }
        break
      }
      case 10:
      case 12:
        value = references(length)
        break
      case 13: {
        const elements = references(length * 2)
        const keys = elements.slice(0, length)
        assert(keys.every((key) => typeof key === 'string'))
        value = Object.fromEntries(keys.map((key, i) => [key, elements[length + i]]))
        break
      }
      default:
        throw new Error(`unsupported binary plist type ${type}`)
    }
    visiting.delete(ref)
    cache.set(ref, value)
    return value
  }
  return visit(root)
}

export function parsePlistBytes(
  source: Uint8Array,
  parseXml: (source: string) => unknown = parsePlistSource,
): unknown {
  const bytes = Buffer.from(source)
  return bytes.subarray(0, 8).toString('ascii') === 'bplist00'
    ? parseBinaryPlist(bytes)
    : parseXml(bytes.toString('utf8'))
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

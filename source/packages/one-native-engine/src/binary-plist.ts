// callers choose how to represent bytes, integer precision and archive UIDs.
type Value<T> =
  | string
  | number
  | boolean
  | Date
  | T
  | Value<T>[]
  | { [key: string]: Value<T> }

function check(condition: boolean): asserts condition {
  if (!condition) throw new Error('invalid binary plist')
}

export function isBinaryPlist(bytes: Uint8Array): boolean {
  // bplist00
  return (
    bytes.length >= 8 &&
    new DataView(bytes.buffer, bytes.byteOffset, 8).getBigUint64(0) ===
      0x62706c6973743030n
  )
}

export function readBinaryPlist<T>(
  bytes: Uint8Array,
  options: {
    onData: (bytes: Uint8Array) => T
    onInteger?: (value: bigint) => T
    onReal?: (value: number) => T
    onUID?: (uid: number) => T
    nullValue?: T
    rootKey?: string
  },
): Value<T> {
  check(bytes.length >= 40 && isBinaryPlist(bytes))
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  let utf8: TextDecoder | undefined
  let utf16: TextDecoder | undefined
  const trailer = bytes.length - 32
  const offsetWidth = bytes[trailer + 6]!
  const refWidth = bytes[trailer + 7]!
  check(offsetWidth > 0 && offsetWidth <= 8 && refWidth > 0 && refWidth <= 8)
  const count = Number(view.getBigUint64(trailer + 8))
  const root = Number(view.getBigUint64(trailer + 16))
  const table = Number(view.getBigUint64(trailer + 24))
  check(
    table >= 8 &&
      table < trailer &&
      count > 0 &&
      count <= (trailer - table) / offsetWidth,
  )
  const unsigned = (at: number, width: number): bigint => {
    check(at >= 8 && at + width <= trailer)
    let result = 0n
    for (let i = at; i < at + width; i++) result = result * 256n + BigInt(bytes[i]!)
    return result
  }
  const cache = new Map<number, Value<T>>()
  const visiting = new Set<number>()
  const visit = (ref: number): Value<T> => {
    check(ref >= 0 && ref < count && !visiting.has(ref))
    if (cache.has(ref)) return cache.get(ref)!
    visiting.add(ref)
    const at = Number(unsigned(table + ref * offsetWidth, offsetWidth))
    check(at >= 8 && at < table)
    const marker = bytes[at]!
    const type = marker >> 4
    let length = marker & 15
    let data = at + 1
    if (length === 15 && [4, 5, 6, 7, 10, 12, 13].includes(type)) {
      check(data < table && bytes[data]! >> 4 === 1)
      const width = 2 ** (bytes[data]! & 15)
      check(width <= 8 && data + 1 + width <= table)
      length = Number(unsigned(data + 1, width))
      data += 1 + width
    }
    const end = (size: number): number => {
      check(Number.isSafeInteger(size) && data + size <= table)
      return data + size
    }
    const reference = (i: number) =>
      visit(Number(unsigned(data + i * refWidth, refWidth)))
    let value: Value<T>
    switch (type) {
      case 0:
        if (marker === 0 && options.nullValue !== undefined) {
          value = options.nullValue
          break
        }
        check(marker === 8 || marker === 9)
        value = marker === 9
        break
      case 1: {
        const size = 2 ** length
        check(size <= 16)
        end(size)
        const raw = unsigned(data, size)
        const signed = size >= 8 ? BigInt.asIntN(size * 8, raw) : raw
        value = options.onInteger ? options.onInteger(signed) : Number(signed)
        break
      }
      case 2: {
        check(length === 2 || length === 3)
        end(2 ** length)
        const real = length === 2 ? view.getFloat32(data) : view.getFloat64(data)
        value = options.onReal ? options.onReal(real) : real
        break
      }
      case 3:
        check(length === 3)
        end(8)
        value = new Date(Date.UTC(2001, 0, 1) + view.getFloat64(data) * 1000)
        break
      case 4:
        value = options.onData(bytes.subarray(data, end(length)))
        break
      case 5:
      case 7:
        value = (utf8 ??= new TextDecoder()).decode(bytes.subarray(data, end(length)))
        break
      case 6:
        value = (utf16 ??= new TextDecoder('utf-16be')).decode(
          bytes.subarray(data, end(length * 2)),
        )
        break
      case 8: {
        if (!options.onUID) throw new Error(`unsupported binary plist type ${type}`)
        const size = length + 1
        check(size >= 1 && size <= 8)
        end(size)
        value = options.onUID(Number(unsigned(data, size)))
        break
      }
      case 10:
      case 12:
        end(length * refWidth)
        value = Array.from({ length }, (_, i) => reference(i))
        break
      case 13: {
        end(length * 2 * refWidth)
        const entries: [string, Value<T>][] = []
        for (let i = 0; i < length; i++) {
          const key = reference(i)
          check(typeof key === 'string')
          if (ref !== root || options.rootKey === undefined || options.rootKey === key) {
            entries.push([key, reference(length + i)])
          }
        }
        value = Object.fromEntries(entries)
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

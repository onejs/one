import { enumOrdinal, styleField, type StyleKey } from '../core/style/schema'
import { STYLE_ENTRY_BYTES, StyleUnit, type TransformUnit } from './coreContract'

// style record entries by schema key, encoded into the bytes
// peach_txn_set_style takes. the same bytes reach every tier.
export type StyleEntry = {
  field: number
  unit: StyleUnit | TransformUnit
  value: readonly [number, number, number, number]
  // a text entry's string, carried as utf-8 in the entries after it
  text?: string
}

const entry = (key: StyleKey, unit: StyleUnit, a: number, b = 0, c = 0, d = 0) => ({
  field: styleField(key),
  unit,
  value: [a, b, c, d] as const,
})

export const style = {
  number: (key: StyleKey, value: number): StyleEntry =>
    entry(key, StyleUnit.number, value),
  ordinal: (key: StyleKey, member: string): StyleEntry =>
    entry(key, StyleUnit.number, enumOrdinal(key, member)),
  point: (key: StyleKey, value: number): StyleEntry => entry(key, StyleUnit.point, value),
  percent: (key: StyleKey, value: number): StyleEntry =>
    entry(key, StyleUnit.percent, value),
  auto: (key: StyleKey): StyleEntry => entry(key, StyleUnit.auto, 0),
  unset: (key: StyleKey): StyleEntry => entry(key, StyleUnit.unset, 0),
  text: (key: StyleKey, text: string): StyleEntry => ({
    ...entry(key, StyleUnit.text, 0),
    text,
  }),
  // an opaque 0xrrggbb color in normalized channels
  rgb: (key: StyleKey, hex: number): StyleEntry =>
    entry(
      key,
      StyleUnit.number,
      ((hex >> 16) & 0xff) / 255,
      ((hex >> 8) & 0xff) / 255,
      (hex & 0xff) / 255,
      1,
    ),
}

// device JavaScriptCore has no TextEncoder; a lone surrogate becomes U+FFFD as TextEncoder writes it
export function utf8(text: string): Uint8Array {
  const bytes = new Uint8Array(text.length * 3)
  return bytes.subarray(0, writeUtf8(text, bytes, 0))
}

export function writeUtf8(text: string, bytes: Uint8Array, offset: number): number {
  let at = offset
  const len = text.length
  for (let index = 0; index < len; ++index) {
    let point = text.charCodeAt(index)
    if (point < 0x80) {
      bytes[at++] = point
      continue
    }
    if (point >= 0xd800 && point < 0xe000) {
      const low = text.charCodeAt(index + 1)
      if (point < 0xdc00 && low >= 0xdc00 && low < 0xe000) {
        point = 0x10000 + ((point - 0xd800) << 10) + low - 0xdc00
        ++index
      } else point = 0xfffd
    }
    if (point < 0x800) bytes[at++] = 0xc0 | (point >> 6)
    else {
      if (point < 0x10000) bytes[at++] = 0xe0 | (point >> 12)
      else {
        bytes[at++] = 0xf0 | (point >> 18)
        bytes[at++] = 0x80 | ((point >> 12) & 63)
      }
      bytes[at++] = 0x80 | ((point >> 6) & 63)
    }
    bytes[at++] = 0x80 | (point & 63)
  }
  return at - offset
}

export class StyleRecords {
  private bytes: Uint8Array
  private view: DataView
  private offset = 0

  constructor(capacity = 0) {
    this.bytes = new Uint8Array(capacity)
    this.view = new DataView(this.bytes.buffer)
  }

  reset() {
    this.offset = 0
  }

  encode(entries: readonly StyleEntry[]): Uint8Array {
    const start = this.offset
    for (const { field, unit, value, text } of entries) {
      const offset = this.offset
      const payload = offset + STYLE_ENTRY_BYTES
      const limit =
        payload +
        Math.ceil(((text?.length ?? 0) * 3) / STYLE_ENTRY_BYTES) * STYLE_ENTRY_BYTES
      if (limit > this.bytes.length) {
        const next = new Uint8Array(Math.max(limit, this.bytes.length * 2))
        next.set(this.bytes.subarray(0, offset))
        this.bytes = next
        this.view = new DataView(next.buffer)
      }
      const length = text === undefined ? 0 : writeUtf8(text, this.bytes, payload)
      this.offset = payload + Math.ceil(length / STYLE_ENTRY_BYTES) * STYLE_ENTRY_BYTES
      this.bytes.fill(0, payload + length, this.offset)
      this.view.setUint32(offset, field, true)
      this.view.setUint32(offset + 4, unit, true)
      for (let lane = 0; lane < 4; lane++)
        this.view.setFloat64(
          offset + 8 + lane * 8,
          lane === 0 && text !== undefined ? length : value[lane]!,
          true,
        )
    }
    return this.bytes.subarray(start, this.offset)
  }
}

export function styleRecord(entries: readonly StyleEntry[]): Uint8Array {
  return new StyleRecords(entries.length * STYLE_ENTRY_BYTES).encode(entries)
}

// a record's entries as written; the reader validates fields and units
export type RecordEntry = {
  field: number
  unit: number
  value: [number, number, number, number]
  text?: string
}

export function readStyleRecord(
  record: Uint8Array,
  decode: (bytes: Uint8Array) => string = (bytes) =>
    new TextDecoder('utf-8', { fatal: true }).decode(bytes),
): RecordEntry[] {
  const view = new DataView(record.buffer, record.byteOffset, record.byteLength)
  const entries: RecordEntry[] = []
  for (let offset = 0; offset < record.byteLength; offset = nextEntry(view, offset)) {
    const lane = (index: number) => view.getFloat64(offset + 8 + index * 8, true)
    const value: RecordEntry['value'] = [lane(0), lane(1), lane(2), lane(3)]
    const unit = view.getUint32(offset + 4, true)
    const entry: RecordEntry = { field: view.getUint32(offset, true), unit, value }
    if (unit === StyleUnit.text) {
      const start = record.byteOffset + offset + STYLE_ENTRY_BYTES
      entry.text = decode(new Uint8Array(record.buffer, start, value[0]))
    }
    entries.push(entry)
  }
  return entries
}

// the entries of `fields` alone: a computed style holds every one its element has
export function readStyleFields(
  record: Uint8Array,
  fields: ReadonlySet<number>,
): RecordEntry[] {
  const view = new DataView(record.buffer, record.byteOffset, record.byteLength)
  const entries: RecordEntry[] = []
  for (let offset = 0; offset < record.byteLength; ) {
    const next = nextEntry(view, offset)
    if (fields.has(view.getUint32(offset, true)))
      entries.push(...readStyleRecord(record.subarray(offset, next)))
    offset = next
  }
  return entries
}

// a text entry's string fills the entries after it
function nextEntry(view: DataView, offset: number) {
  const next = offset + STYLE_ENTRY_BYTES
  if (view.getUint32(offset + 4, true) !== StyleUnit.text) return next
  const length = view.getFloat64(offset + 8, true)
  return next + Math.ceil(length / STYLE_ENTRY_BYTES) * STYLE_ENTRY_BYTES
}

const utf8Encoder = new TextEncoder()

export function encodeWasmNumber(value: number): number[] {
  if (value < 0x80) return [value]
  if (value < 0x4000) return [(value & 0x7f) | 0x80, value >>> 7]
  if (value < 0x200000) {
    return [(value & 0x7f) | 0x80, ((value >>> 7) & 0x7f) | 0x80, value >>> 14]
  }
  const bytes: number[] = []
  for (let rest = value; ;) {
    const byte = rest % 128
    rest = Math.floor(rest / 128)
    if (rest === 0) {
      bytes.push(byte)
      return bytes
    }
    bytes.push(byte | 128)
  }
}

export function encodeWasmSigned(value: bigint): number[] {
  const out: number[] = []
  for (;;) {
    const byte = Number(value & 127n)
    value >>= 7n
    if ((value === 0n && !(byte & 64)) || (value === -1n && byte & 64)) {
      out.push(byte)
      return out
    }
    out.push(byte | 128)
  }
}

export function encodeWasmName(name: string): number[] {
  const n = name.length
  const prefix = encodeWasmNumber(n)
  const pLen = prefix.length
  const out = new Array<number>(pLen + n)
  for (let i = 0; i < pLen; i++) out[i] = prefix[i]!
  for (let i = 0; i < n; i++) {
    const c = name.charCodeAt(i)
    if (c >= 0x80) {
      const bytes = utf8Encoder.encode(name)
      return [...encodeWasmNumber(bytes.length), ...bytes]
    }
    out[pLen + i] = c
  }
  return out
}

export function readULEB(
  bytes: Uint8Array,
  offset: number,
  end = bytes.length,
): [number, number] {
  if (offset < end) {
    const first = bytes[offset]!
    if (first < 128) return [first, offset + 1]
  }
  let value = 0
  for (let shift = 0; ; shift += 7) {
    if (offset >= end || shift > 63) throw new Error('invalid wasm integer')
    const byte = bytes[offset++]!
    value += (byte & 127) * 2 ** shift
    if (!(byte & 128)) return [value, offset]
  }
}

export function readSLEB(
  bytes: Uint8Array,
  offset: number,
  end = bytes.length,
): [bigint, number] {
  let value = 0n
  let shift = 0n
  let byte = 0
  do {
    if (offset >= end || shift > 70n) throw new Error('invalid wasm integer')
    byte = bytes[offset++]!
    value |= BigInt(byte & 0x7f) << shift
    shift += 7n
  } while (byte & 0x80)
  if (byte & 0x40) value -= 1n << shift
  return [value, offset]
}

export function skipLEB(bytes: Uint8Array, offset: number): number {
  while ((bytes[offset++]! & 0x80) !== 0) {}
  return offset
}

export function readWasmSection(bytes: Uint8Array, start: number, end: number) {
  const rawBuf = Buffer.isBuffer(bytes)
    ? bytes
    : Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  let at = start
  const number = () => {
    if (at < end) {
      const b0 = bytes[at]!
      if (b0 < 128) {
        at++
        return b0
      }
      if (at + 1 < end) {
        const b1 = bytes[at + 1]!
        if (b1 < 128) {
          at += 2
          return (b0 & 127) | (b1 << 7)
        }
        if (at + 2 < end) {
          const b2 = bytes[at + 2]!
          if (b2 < 128) {
            at += 3
            return (b0 & 127) | ((b1 & 127) << 7) | (b2 << 14)
          }
        }
      }
    }
    let value = 0
    for (let shift = 0; ; shift += 7) {
      if (at >= end || shift > 63) throw new Error('invalid wasm integer')
      const byte = bytes[at++]!
      value += (byte & 127) * 2 ** shift
      if (!(byte & 128)) return value
    }
  }
  return {
    number,
    byte: () => {
      if (at >= end) throw new Error('truncated wasm section')
      return bytes[at++]!
    },
    name: () => {
      const length = number()
      const nameStart = at
      at += length
      if (at > end) throw new Error('truncated wasm name')
      return rawBuf.toString('utf8', nameStart, at)
    },
    skip: (length: number) => {
      at += length
      if (at > end) throw new Error('truncated wasm section')
    },
    position: () => at,
    done: () => at === end,
  }
}

export function wasmSections(
  bytes: Uint8Array,
): { id: number; offset: number; start: number; end: number }[] {
  const len = bytes.length
  if (
    len < 8 ||
    bytes[0] !== 0x00 ||
    bytes[1] !== 0x61 ||
    bytes[2] !== 0x73 ||
    bytes[3] !== 0x6d ||
    bytes[4] !== 0x01 ||
    bytes[5] !== 0x00 ||
    bytes[6] !== 0x00 ||
    bytes[7] !== 0x00
  )
    throw new Error('not a wasm module')
  const found: { id: number; offset: number; start: number; end: number }[] = []
  for (let at = 8; at < len;) {
    const id = bytes[at]!
    const [size, start] = readULEB(bytes, at + 1, len)
    if (start + size > len) throw new Error('truncated wasm section')
    found.push({ id, offset: at, start, end: start + size })
    at = start + size
  }
  return found
}

export function wasmObjectDataSegment(bytes: Buffer, name: string): Buffer | undefined {
  const sections = wasmSections(bytes)
  const data = sections.find(({ id }) => id === 11)
  if (!data) return
  for (const section of sections) {
    if (section.id !== 0) continue
    const linking = readWasmSection(bytes, section.start, section.end)
    if (linking.name() !== 'linking' || linking.number() !== 2) continue
    while (!linking.done()) {
      const kind = linking.byte()
      const size = linking.number()
      const start = linking.position()
      linking.skip(size)
      if (kind !== 5) continue
      const info = readWasmSection(bytes, start, start + size)
      const count = info.number()
      const segments = readWasmSection(bytes, data.start, data.end)
      if (count !== segments.number()) return
      for (let i = 0; i < count; i++) {
        const segmentName = info.name()
        info.number()
        info.number()
        const mode = segments.number()
        if (mode > 2) return
        if (mode === 2) segments.number()
        if (mode !== 1) {
          const opcode = segments.byte()
          if (opcode !== 0x41 && opcode !== 0x42 && opcode !== 0x23) return
          segments.number()
          if (segments.byte() !== 0x0b) return
        }
        const length = segments.number()
        const offset = segments.position()
        segments.skip(length)
        if (segmentName === name) return bytes.subarray(offset, offset + length)
      }
    }
  }
}

export function withoutWasmDebugNames(bytes: Buffer): Buffer {
  const pieces: Buffer[] = []
  let offset = 0
  for (const section of wasmSections(bytes)) {
    if (
      section.id !== 0 ||
      readWasmSection(bytes, section.start, section.end).name() !== 'name'
    )
      continue
    pieces.push(bytes.subarray(offset, section.offset))
    offset = section.end
  }
  if (offset === 0) return bytes
  if (offset === bytes.length && pieces.length === 1) return pieces[0]!
  return Buffer.concat([...pieces, bytes.subarray(offset)])
}

export function readWasmImportSection(buf: Uint8Array, rawBuf: Buffer, start: number) {
  let cur = start
  const readU = () => {
    const first = buf[cur++]!
    if (first < 0x80) return first
    let value = first & 0x7f
    let shift = 7
    for (;;) {
      const byte = buf[cur++]!
      value += (byte & 0x7f) * 2 ** shift
      if (byte < 0x80) return value
      shift += 7
    }
  }
  let importsDlsym = false
  const importFuncNames: string[] = []
  const importFuncModules: string[] = []
  const importGlobalNames: string[] = []
  const importTableNames: string[] = []
  const importEventNames: string[] = []
  const cnt = readU()
  for (let i = 0; i < cnt; i++) {
    const mLen = readU()
    const mName = rawBuf.toString('utf8', cur, cur + mLen)
    cur += mLen
    const fLen = readU()
    const fName = rawBuf.toString('utf8', cur, cur + fLen)
    cur += fLen
    const kind = buf[cur++]!
    if (kind === 0) {
      cur = skipLEB(buf, cur)
      importFuncNames.push(fName)
      importFuncModules.push(mName)
      if (mName === 'env' && fName === 'dlsym') importsDlsym = true
    } else if (kind === 1 || kind === 2) {
      if (kind === 1) cur++
      const fl = readU()
      cur = skipLEB(buf, cur)
      if (fl & 1) cur = skipLEB(buf, cur)
      if (kind === 1) importTableNames.push(fName)
    } else if (kind === 3) {
      cur += 2
      importGlobalNames.push(fName)
    } else if (kind === 4) {
      cur++
      cur = skipLEB(buf, cur)
      importEventNames.push(fName)
    }
  }
  return {
    cur,
    importsDlsym,
    importFuncNames,
    importFuncModules,
    importGlobalNames,
    importTableNames,
    importEventNames,
  }
}

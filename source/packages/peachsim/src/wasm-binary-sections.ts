export function encodeWasmNumber(value: number): number[] {
  const bytes: number[] = []
  for (let rest = value; ; ) {
    const byte = rest % 128
    rest = Math.floor(rest / 128)
    if (rest === 0) return [...bytes, byte]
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
  const bytes = new TextEncoder().encode(name)
  return [...encodeWasmNumber(bytes.length), ...bytes]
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
  let at = start
  const number = () => {
    const [value, next] = readULEB(bytes, at, end)
    at = next
    return value
  }
  return {
    number,
    byte: () => {
      if (at >= end) throw new Error('truncated wasm section')
      return bytes[at++]!
    },
    name: () => {
      const length = number()
      at += length
      if (at > end) throw new Error('truncated wasm name')
      return Buffer.from(bytes.buffer, bytes.byteOffset + at - length, length).toString()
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
  if (Buffer.from(bytes.subarray(0, 8)).toString('hex') !== '0061736d01000000')
    throw new Error('not a wasm module')
  const found: { id: number; offset: number; start: number; end: number }[] = []
  for (let at = 8; at < bytes.length; ) {
    const header = readWasmSection(bytes, at, bytes.length)
    const id = header.byte()
    const size = header.number()
    const start = header.position()
    if (start + size > bytes.length) throw new Error('truncated wasm section')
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
  return offset === 0 ? bytes : Buffer.concat([...pieces, bytes.subarray(offset)])
}

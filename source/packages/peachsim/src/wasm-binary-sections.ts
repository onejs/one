const utf8Encoder = new TextEncoder()

// llvm's relocTypeHasAddend. function indices carry no addend.
export const ADDEND_RELOCATIONS = new Set([
  3, 4, 5, 8, 9, 11, 14, 15, 16, 17, 21, 22, 23, 25, 27,
])
export const ADDEND_RELOC_MASK = [...ADDEND_RELOCATIONS].reduce(
  (mask, type) => mask | (1 << type),
  0,
)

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

export const SIGNATURE_MISMATCH_PREFIX = 'signature_mismatch:'
const WASM_I32 = 0x7f
const WASM_I64 = 0x7e

function isWasmInt(type: number): boolean {
  return type === WASM_I32 || type === WASM_I64
}

// images without a linking section can name a function several times. only
// an export identifies the external definition when a local has the same name.
function signatureTargets(bytes: Buffer, sections: ReturnType<typeof wasmSections>) {
  const nameSection = sections.find(
    (section) =>
      section.id === 0 &&
      readWasmSection(bytes, section.start, section.end).name() === 'name',
  )
  if (
    !nameSection ||
    bytes
      .subarray(nameSection.start, nameSection.end)
      .indexOf(SIGNATURE_MISMATCH_PREFIX) < 0
  )
    return null

  const nameReader = readWasmSection(bytes, nameSection.start, nameSection.end)
  nameReader.name()
  const nameToFunc = new Map<string, number | undefined>()
  const mismatches: { stubIdx: number; targetName: string }[] = []
  while (!nameReader.done()) {
    const subId = nameReader.byte()
    const subSize = nameReader.number()
    const subStart = nameReader.position()
    nameReader.skip(subSize)
    if (subId !== 1) continue
    const sub = readWasmSection(bytes, subStart, subStart + subSize)
    const count = sub.number()
    for (let i = 0; i < count; i++) {
      const idx = sub.number()
      const name = sub.name()
      if (name.startsWith(SIGNATURE_MISMATCH_PREFIX)) {
        mismatches.push({
          stubIdx: idx,
          targetName: name.slice(SIGNATURE_MISMATCH_PREFIX.length),
        })
      } else {
        nameToFunc.set(name, nameToFunc.has(name) ? undefined : idx)
      }
    }
  }
  if (!mismatches.length) return null
  const exports = sections.find((s) => s.id === 7)
  if (exports) {
    const r = readWasmSection(bytes, exports.start, exports.end)
    for (let n = r.number(); n > 0; n--) {
      const name = r.name()
      const kind = r.byte()
      const index = r.number()
      if (kind === 0) nameToFunc.set(name, index)
    }
  }
  const targets = new Map<number, number>()
  for (const { stubIdx, targetName } of mismatches) {
    const index = nameToFunc.get(targetName)
    if (index !== undefined) targets.set(stubIdx, index)
  }
  return targets
}

/** forward wasm-ld traps for arm64 integer width differences and discarded results. */
export function repairWasmSignatureMismatches(
  bytes: Buffer,
  linkedTargets?: ReadonlyMap<number, number>,
): Buffer | null {
  const sections = wasmSections(bytes)
  const targets = linkedTargets ?? signatureTargets(bytes, sections)
  if (!targets?.size) return null

  const typeSection = sections.find((s) => s.id === 1)
  const importSection = sections.find((s) => s.id === 2)
  const funcSection = sections.find((s) => s.id === 3)
  const codeSection = sections.find((s) => s.id === 10)
  if (!typeSection || !funcSection || !codeSection) return null

  const types: { params: number[]; results: number[] }[] = []
  {
    const r = readWasmSection(bytes, typeSection.start, typeSection.end)
    const count = r.number()
    for (let i = 0; i < count; i++) {
      if (r.byte() !== 0x60) return null
      const pCount = r.number()
      const params: number[] = []
      for (let p = 0; p < pCount; p++) params.push(r.byte())
      const rCount = r.number()
      const results: number[] = []
      for (let res = 0; res < rCount; res++) results.push(r.byte())
      types.push({ params, results })
    }
  }

  const funcTypeIndices: number[] = []
  if (importSection) {
    const r = readWasmSection(bytes, importSection.start, importSection.end)
    const count = r.number()
    for (let i = 0; i < count; i++) {
      r.name()
      r.name()
      const kind = r.byte()
      if (kind === 0x00) {
        funcTypeIndices.push(r.number())
      } else if (kind === 0x01) {
        r.byte()
        const flags = r.byte()
        r.number()
        if (flags & 1) r.number()
      } else if (kind === 0x02) {
        const flags = r.byte()
        r.number()
        if (flags & 1) r.number()
      } else if (kind === 0x03) {
        r.byte()
        r.byte()
      } else if (kind === 0x04) {
        r.byte()
        r.number()
      } else {
        return null
      }
    }
  }
  const numImportedFuncs = funcTypeIndices.length
  {
    const r = readWasmSection(bytes, funcSection.start, funcSection.end)
    const count = r.number()
    for (let i = 0; i < count; i++) funcTypeIndices.push(r.number())
  }

  const codeReader = readWasmSection(bytes, codeSection.start, codeSection.end)
  const codeCount = codeReader.number()
  const bodies: { entryStart: number; bodyStart: number; end: number }[] = []
  for (let i = 0; i < codeCount; i++) {
    const entryStart = codeReader.position()
    const bodySize = codeReader.number()
    const bodyStart = codeReader.position()
    codeReader.skip(bodySize)
    bodies.push({ entryStart, bodyStart, end: bodyStart + bodySize })
  }

  const replacements = new Map<number, Buffer>()
  for (const [stubIdx, targetIdx] of targets) {
    const defIdx = stubIdx - numImportedFuncs
    if (defIdx < 0 || defIdx >= bodies.length || targetIdx === stubIdx) continue
    const entry = bodies[defIdx]!
    // only replace wasm-ld's exact synthetic unreachable stub: 0 locals, unreachable, end
    if (
      entry.end - entry.bodyStart !== 3 ||
      bytes[entry.bodyStart] !== 0x00 ||
      bytes[entry.bodyStart + 1] !== 0x00 ||
      bytes[entry.bodyStart + 2] !== 0x0b
    )
      continue
    const callerTypeIdx = funcTypeIndices[stubIdx]
    const calleeTypeIdx = funcTypeIndices[targetIdx]
    if (callerTypeIdx === undefined || calleeTypeIdx === undefined) continue
    const caller = types[callerTypeIdx]
    const callee = types[calleeTypeIdx]
    if (!caller || !callee) continue
    if (caller.params.length < callee.params.length) continue
    let paramsOk = true
    for (let i = 0; i < callee.params.length; i++) {
      const cp = caller.params[i]!
      const tp = callee.params[i]!
      if (cp !== tp && !(isWasmInt(cp) && isWasmInt(tp))) {
        paramsOk = false
        break
      }
    }
    if (!paramsOk) continue
    const sameResults =
      caller.results.length === callee.results.length &&
      caller.results.every((r, i) => r === callee.results[i])
    const dropResult = caller.results.length === 0 && callee.results.length === 1
    const intResult =
      caller.results.length === 1 &&
      callee.results.length === 1 &&
      isWasmInt(caller.results[0]!) &&
      isWasmInt(callee.results[0]!)
    if (!sameResults && !dropResult && !intResult) continue

    const body: number[] = [0x00]
    for (let i = 0; i < callee.params.length; i++) {
      body.push(0x20, ...encodeWasmNumber(i))
      // writing an arm64 W register clears the upper half of its X register.
      if (caller.params[i] === WASM_I32 && callee.params[i] === WASM_I64) body.push(0xad)
      else if (caller.params[i] === WASM_I64 && callee.params[i] === WASM_I32)
        body.push(0xa7)
    }
    body.push(0x10, ...encodeWasmNumber(targetIdx))
    if (dropResult) body.push(0x1a)
    else if (
      !sameResults &&
      caller.results[0] === WASM_I64 &&
      callee.results[0] === WASM_I32
    )
      body.push(0xad)
    else if (
      !sameResults &&
      caller.results[0] === WASM_I32 &&
      callee.results[0] === WASM_I64
    )
      body.push(0xa7)
    body.push(0x0b)
    replacements.set(defIdx, Buffer.from([...encodeWasmNumber(body.length), ...body]))
  }
  if (replacements.size === 0) return null

  const codeParts: Buffer[] = [Buffer.from(encodeWasmNumber(codeCount))]
  let runStart = bodies[0]!.entryStart
  for (let i = 0; i < bodies.length; i++) {
    const replacement = replacements.get(i)
    if (!replacement) continue
    const entry = bodies[i]!
    if (runStart < entry.entryStart)
      codeParts.push(bytes.subarray(runStart, entry.entryStart))
    codeParts.push(replacement)
    runStart = entry.end
  }
  if (runStart < codeSection.end)
    codeParts.push(bytes.subarray(runStart, codeSection.end))
  const newCodePayload = Buffer.concat(codeParts)
  const newCodeSection = Buffer.concat([
    Buffer.from([10, ...encodeWasmNumber(newCodePayload.length)]),
    newCodePayload,
  ])
  return Buffer.concat([
    bytes.subarray(0, codeSection.offset),
    newCodeSection,
    bytes.subarray(codeSection.end),
  ])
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

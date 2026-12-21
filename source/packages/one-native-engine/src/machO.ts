interface LoadCommand {
  type: number
  offset: number
  size: number
}

function commands(binary: Buffer): LoadCommand[] {
  if (binary.length < 32 || binary.readUInt32LE(0) !== 0xfeedfacf) {
    throw new Error('Bun requires a thin little-endian 64-bit Mach-O image')
  }
  const count = binary.readUInt32LE(16)
  const end = 32 + binary.readUInt32LE(20)
  if (end > binary.length) throw new Error('Mach-O load commands exceed the image')
  const result: LoadCommand[] = []
  let offset = 32
  for (let index = 0; index < count; index++) {
    if (offset + 8 > end) throw new Error('Mach-O load command header is truncated')
    const type = binary.readUInt32LE(offset)
    const size = binary.readUInt32LE(offset + 4)
    if (size < 8 || size % 8 || offset + size > end)
      throw new Error('invalid Mach-O load command size')
    result.push({ type, offset, size })
    offset += size
  }
  if (offset !== end) throw new Error('Mach-O load command count does not match its size')
  return result
}

function name(binary: Buffer, offset: number, end: number): string {
  const zero = binary.indexOf(0, offset)
  if (zero < offset || zero >= end) throw new Error('Mach-O name is not terminated')
  return binary.toString('utf8', offset, zero)
}

export function nativeRuntimeTemplate(source: Buffer): Buffer {
  const binary = Buffer.from(source)
  const loadCommands = commands(binary)
  const identity = loadCommands.find(({ type, offset, size }) => {
    if (type !== 0xd) return false
    if (size < 24) throw new Error('Mach-O dylib identity is truncated')
    const at = offset + binary.readUInt32LE(offset + 8)
    if (at < offset + 24 || at >= offset + size)
      throw new Error('invalid Mach-O dylib identity offset')
    return name(binary, at, offset + size) === '@rpath/Bun.framework/Bun'
  })
  if (!identity) throw new Error('runtime is not @rpath/Bun.framework/Bun')
  binary.writeUInt32LE(0xc, identity.offset)
  const encryption = loadCommands.find(({ type }) => type === 0x2c)
  if (encryption) {
    if (encryption.size !== 24) throw new Error('invalid Mach-O encryption command size')
    const end = 32 + binary.readUInt32LE(20)
    binary.copy(binary, encryption.offset, encryption.offset + encryption.size, end)
    binary.fill(0, end - encryption.size, end)
    binary.writeUInt32LE(loadCommands.length - 1, 16)
    binary.writeUInt32LE(end - 32 - encryption.size, 20)
  }
  return binary
}

// bun splits a payload that holds compiled code into back-to-back data, code and data segments
export function compiledProgramRange(binary: Buffer) {
  let range: { address: number; offset: number; size: number } | undefined
  for (const { type, offset, size } of commands(binary)) {
    if (type !== 0x19) continue
    if (size < 72) throw new Error('Mach-O segment is truncated')
    if (!name(binary, offset + 8, offset + 24).startsWith('__BUN')) continue
    if (binary.readUInt32LE(offset + 64) !== 1 || size < 152)
      throw new Error('Bun payload segment needs one section')
    const address = Number(binary.readBigUInt64LE(offset + 104))
    const length = Number(binary.readBigUInt64LE(offset + 112))
    const start = binary.readUInt32LE(offset + 120)
    if (!range) range = { address, offset: start, size: length }
    else if (
      start !== range.offset + range.size ||
      address !== range.address + range.size
    )
      throw new Error('Bun payload parts are not contiguous')
    else range.size += length
  }
  if (!range) throw new Error('Mach-O image has no Bun compiled program')
  if (range.offset + range.size > binary.length)
    throw new Error('Bun program exceeds the image')
  return range
}

export function extractCompiledProgram(binary: Buffer): Buffer {
  const { offset, size } = compiledProgramRange(binary)
  return Buffer.from(binary.subarray(offset, offset + size))
}

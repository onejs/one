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

export function extractCompiledProgram(binary: Buffer): Buffer {
  for (const { type, offset, size } of commands(binary)) {
    if (type !== 0x19) continue
    if (size < 72) throw new Error('Mach-O segment is truncated')
    if (!name(binary, offset + 8, offset + 24).startsWith('__BUN')) continue
    const count = binary.readUInt32LE(offset + 64)
    if (72 + count * 80 > size)
      throw new Error('Mach-O sections exceed their segment command')
    for (let section = 0; section < count; section++) {
      const at = offset + 72 + 80 * section
      if (!name(binary, at, at + 16).startsWith('__bun')) continue
      const length = binary.readBigUInt64LE(at + 40)
      const start = binary.readUInt32LE(at + 48)
      if (BigInt(start) + length > BigInt(binary.length))
        throw new Error('Bun program exceeds the image')
      return Buffer.from(binary.subarray(start, start + Number(length)))
    }
  }
  throw new Error('Mach-O image has no Bun compiled program')
}

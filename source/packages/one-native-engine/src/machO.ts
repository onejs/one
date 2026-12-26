import { closeSync, openSync, readSync, statSync } from 'node:fs'

export function readMachO(path: string) {
  const fileSize = statSync(path).size
  function read(offset: number, size: number) {
    if (offset + size > fileSize) throw new Error('Mach-O read exceeds the image')
    const buffer = Buffer.allocUnsafe(size)
    const fd = openSync(path, 'r')
    try {
      let done = 0
      while (done < size) {
        const length = readSync(fd, buffer, done, size - done, offset + done)
        if (!length) throw new Error('truncated Mach-O image')
        done += length
      }
      return buffer
    } finally {
      closeSync(fd)
    }
  }

  // the load commands locate the UUID and payload without loading the engine.
  const prefix = read(0, 32)
  if (prefix.readUInt32LE(0) !== 0xfeedfacf || prefix.readUInt32LE(4) !== 0x100000c)
    throw new Error('Bun program needs an arm64 Mach-O executable')
  const count = prefix.readUInt32LE(16)
  const end = 32 + prefix.readUInt32LE(20)
  const bytes = read(0, end)
  const commands: { type: number; offset: number; size: number }[] = []
  let offset = 32
  for (let index = 0; index < count; index++) {
    if (offset + 8 > end) throw new Error('Mach-O load command header is truncated')
    const type = bytes.readUInt32LE(offset)
    const size = bytes.readUInt32LE(offset + 4)
    if (size < 8 || size % 8 || offset + size > end)
      throw new Error('invalid Mach-O load command size')
    commands.push({ type, offset, size })
    offset += size
  }
  if (offset !== end) throw new Error('Mach-O load command count does not match its size')
  const uuid = commands.find((command) => command.type === 0x1b)
  if (!uuid || uuid.size !== 24) throw new Error('Mach-O executable needs LC_UUID')

  function name(at: number) {
    const field = bytes.subarray(at, at + 16)
    const end = field.indexOf(0)
    return field.toString('utf8', 0, end < 0 ? field.length : end)
  }
  const segments = commands
    .filter((command) => command.type === 0x19)
    .map(({ offset, size }) => {
      if (size < 72) throw new Error('Mach-O segment is truncated')
      const count = bytes.readUInt32LE(offset + 64)
      if (72 + count * 80 > size) throw new Error('invalid Mach-O section table')
      return { name: name(offset + 8), offset, count }
    })
  const text = segments.find((segment) => segment.name === '__TEXT')
  if (!text) throw new Error('Mach-O executable needs __TEXT')
  const baseAddress = Number(bytes.readBigUInt64LE(text.offset + 24))

  function range(at: number) {
    const address = Number(bytes.readBigUInt64LE(at + 32))
    const size = Number(bytes.readBigUInt64LE(at + 40))
    const offset = bytes.readUInt32LE(at + 48)
    if (!Number.isSafeInteger(size) || offset + size > fileSize)
      throw new Error('invalid Mach-O section bounds')
    return { address, offset, size }
  }
  function section(segment: string, target: string) {
    for (const item of segments) {
      if (item.name !== segment) continue
      for (let index = 0; index < item.count; index++) {
        const at = item.offset + 72 + index * 80
        if (name(at) === target) return range(at)
      }
    }
    throw new Error(`Mach-O executable needs ${segment},${target}`)
  }

  // bun splits the compiled payload into adjacent data, code and data segments
  function compiledProgramRange() {
    let program: ReturnType<typeof range> | undefined
    for (const segment of segments) {
      if (!segment.name.startsWith('__BUN')) continue
      if (segment.count !== 1) throw new Error('Bun payload segment needs one section')
      const part = range(segment.offset + 72)
      if (!program) program = part
      else if (
        part.offset !== program.offset + program.size ||
        part.address !== program.address + program.size
      )
        throw new Error('Bun payload parts are not contiguous')
      else program.size += part.size
    }
    if (!program) throw new Error('Mach-O image has no Bun compiled program')
    return program
  }

  return {
    header: bytes,
    read,
    commands,
    uuid: uuid.offset + 8,
    baseAddress,
    section,
    compiledProgramRange,
  }
}

// stored and deflated zip entries, using the platform's inflate.

const END = 0x06054b50
const CENTRAL = 0x02014b50
const LOCAL = 0x04034b50

export async function readZip(
  archive: ArrayBuffer,
  want: (name: string) => boolean,
  entryLimit: number,
  totalLimit = 128 << 20,
): Promise<Map<string, Uint8Array>> {
  const view = new DataView(archive)
  const bytes = new Uint8Array(archive)
  const names = new TextDecoder()
  let end = bytes.length - 22
  const earliestEnd = Math.max(0, end - 0xffff)
  while (
    end >= earliestEnd &&
    (view.getUint32(end, true) !== END ||
      end + 22 + view.getUint16(end + 20, true) !== bytes.length)
  )
    end--
  if (end < earliestEnd) throw new Error('not a zip archive')
  const count = view.getUint16(end + 10, true)
  const directory = view.getUint32(end + 16, true)
  const directoryEnd = directory + view.getUint32(end + 12, true)
  if (directoryEnd > end) throw new Error('broken zip directory')
  let at = directory
  let total = 0
  const files = new Map<string, Uint8Array>()
  for (let index = 0; index < count; index++) {
    if (at + 46 > directoryEnd || view.getUint32(at, true) !== CENTRAL)
      throw new Error('broken zip directory')
    const flags = view.getUint16(at + 8, true)
    const method = view.getUint16(at + 10, true)
    const packed = view.getUint32(at + 20, true)
    const size = view.getUint32(at + 24, true)
    const nameLength = view.getUint16(at + 28, true)
    const skip =
      nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true)
    const local = view.getUint32(at + 42, true)
    if (at + 46 + skip > directoryEnd) throw new Error('broken zip directory')
    const name = names.decode(bytes.subarray(at + 46, at + 46 + nameLength))
    at += 46 + skip
    if (
      (flags & 1) !== 0 ||
      size > entryLimit ||
      (method !== 0 && method !== 8) ||
      !want(name)
    )
      continue
    if (local + 30 > directory || view.getUint32(local, true) !== LOCAL)
      throw new Error(`broken zip entry ${name}`)
    const start =
      local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true)
    if (start + packed > directory || (method === 0 && packed !== size))
      throw new Error(`broken zip entry ${name}`)
    total += size
    if (total > totalLimit) throw new Error('zip contents are too large')
    const data = bytes.subarray(start, start + packed)
    const file = method === 0 ? data : await inflate(data, size)
    if (!file || file.byteLength !== size) throw new Error(`broken zip entry ${name}`)
    files.set(name, file)
  }
  return files
}

// a deflated entry, or null when it inflates past the limit its header claimed
async function inflate(data: Uint8Array, limit: number): Promise<Uint8Array | null> {
  const reader = new Blob([new Uint8Array(data)])
    .stream()
    .pipeThrough(new DecompressionStream('deflate-raw'))
    .getReader()
  const chunks: Uint8Array[] = []
  let total = 0
  for (let read = await reader.read(); !read.done; read = await reader.read()) {
    total += read.value.byteLength
    if (total > limit) {
      await reader.cancel()
      return null
    }
    chunks.push(read.value)
  }
  const out = new Uint8Array(total)
  let offset = 0
  for (const chunk of chunks) {
    out.set(chunk, offset)
    offset += chunk.byteLength
  }
  return out
}

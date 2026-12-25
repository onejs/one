// stored and deflated zip entries, using the platform's inflate.
import { readZipDirectory, zipEntryData } from '../zip'

export async function readZip(
  archive: ArrayBuffer,
  want: (name: string) => boolean,
  entryLimit: number,
  totalLimit = 128 << 20,
): Promise<Map<string, Uint8Array>> {
  const directory = readZipDirectory(new Uint8Array(archive))
  let total = 0
  const files = new Map<string, Uint8Array>()
  for (const entry of directory.entries) {
    if (
      entry.encrypted ||
      entry.size > entryLimit ||
      entry.method === 'unsupported' ||
      !want(entry.name)
    )
      continue
    const data = zipEntryData(directory, entry)
    total += entry.size
    if (total > totalLimit) throw new Error('zip contents are too large')
    const file = entry.method === 'stored' ? data : await inflate(data, entry.size)
    if (!file || file.byteLength !== entry.size)
      throw new Error(`broken zip entry ${entry.name}`)
    files.set(entry.name, file)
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

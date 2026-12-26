import { createHash, type Hash } from 'node:crypto'
import { closeSync, openSync, readSync } from 'node:fs'

// compiler and host binaries can be hundreds of MiB. the synchronous hash consumes
// each chunk before the next read so all files can share one buffer.
let block: Buffer | undefined
export function hashFileBytes(hash: Hash, path: string) {
  const buffer = (block ??= Buffer.allocUnsafe(1024 * 1024))
  const fd = openSync(path, 'r')
  try {
    for (;;) {
      const length = readSync(fd, buffer, 0, buffer.length, null)
      if (!length) return hash
      hash.update(buffer.subarray(0, length))
    }
  } finally {
    closeSync(fd)
  }
}

export function sha256(path: string) {
  return hashFileBytes(createHash('sha256'), path).digest('hex')
}

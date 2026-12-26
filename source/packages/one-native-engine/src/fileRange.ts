import { readSync } from 'node:fs'

export function readFileRange(fd: number, offset: number, size: number, label: string) {
  const buffer = Buffer.allocUnsafe(size)
  let done = 0
  while (done < size) {
    const length = readSync(fd, buffer, done, size - done, offset + done)
    if (!length) throw new Error(`truncated ${label}`)
    done += length
  }
  return buffer
}

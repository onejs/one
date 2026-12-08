import { createHash } from 'node:crypto'

export const hashedAssetDirectory = 'c'

export function assetHash(contents: string | Uint8Array, length: number) {
  return createHash('sha256').update(contents).digest('hex').slice(0, length)
}

import { decodeKtx2, isKtx2 } from './ktx2'

declare global {
  var __peachDecodeWorldImage: (bytes: Uint8Array<ArrayBuffer>) => {
    width: number
    height: number
    data: Uint8Array<ArrayBuffer>
  }
}

export function decodeTexture(bytes: Uint8Array<ArrayBuffer>) {
  if (isKtx2(bytes)) return decodeKtx2(bytes)
  return globalThis.__peachDecodeWorldImage(bytes)
}

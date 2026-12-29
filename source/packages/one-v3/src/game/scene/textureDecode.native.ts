import './textureImageContract'
import { decodeKtx2, isKtx2 } from './ktx2'

export function decodeTexture(bytes: Uint8Array<ArrayBuffer>) {
  if (isKtx2(bytes)) return decodeKtx2(bytes)
  return globalThis.__peachDecodeWorldImage(bytes)
}

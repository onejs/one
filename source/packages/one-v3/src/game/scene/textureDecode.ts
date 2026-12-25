import { decodeKtx2, isKtx2, type BlockImage } from './ktx2'

export function decodeTexture(
  bytes: Uint8Array<ArrayBuffer>,
): Promise<ImageBitmap | BlockImage> {
  if (isKtx2(bytes)) return decodeKtx2(bytes)
  return createImageBitmap(new Blob([bytes]), {
    premultiplyAlpha: 'none',
    colorSpaceConversion: 'none',
    imageOrientation: 'none',
  })
}

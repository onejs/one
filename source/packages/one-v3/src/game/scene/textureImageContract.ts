// texture channels may encode vectors or masks, not display colors.
export const textureImageOptions: ImageBitmapOptions = {
  premultiplyAlpha: 'none',
  colorSpaceConversion: 'none',
  imageOrientation: 'none',
}

declare global {
  var __peachDecodeWorldImage: (
    bytes: Uint8Array<ArrayBuffer>,
  ) =>
    | { width: number; height: number; data: Uint8Array<ArrayBuffer> }
    | Promise<ImageBitmap>
}

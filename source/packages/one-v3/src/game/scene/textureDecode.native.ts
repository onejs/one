declare global {
  var __peachDecodeWorldImage: (bytes: Uint8Array<ArrayBuffer>) => {
    width: number
    height: number
    data: Uint8Array<ArrayBuffer>
  }
}

export function decodeTexture(bytes: Uint8Array<ArrayBuffer>) {
  return globalThis.__peachDecodeWorldImage(bytes)
}

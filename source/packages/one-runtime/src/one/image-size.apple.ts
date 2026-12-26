import { resolveImageURL } from '../../../one-v3/src/platform/nativeImageSource'

type ImageSize = { width: number; height: number }

declare global {
  function __peachCall(op: 'getImageSize', request: number, source: string): void
  var peachImageSizeResult: (request: number, width: number, height: number) => void
}

const pending = new Map<number, (width: number, height: number) => void>()
let nextRequest = 0

globalThis.peachImageSizeResult = (request, width, height) => {
  const finish = pending.get(request)
  pending.delete(request)
  finish?.(width, height)
}

export function getImageSize(source: string): Promise<ImageSize> {
  return new Promise((resolve, reject) => {
    const request = ++nextRequest
    pending.set(request, (width, height) => {
      if (width > 0 && height > 0) resolve({ width, height })
      else reject(new Error('Unable to read image dimensions'))
    })
    try {
      __peachCall('getImageSize', request, resolveImageURL(source))
    } catch (error) {
      pending.delete(request)
      reject(error)
    }
  })
}

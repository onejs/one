import { resolveImageURL } from '../../../one-v3/src/platform/nativeImageSource'

type ImageSize = { width: number; height: number }
type ImageHeaders = Record<string, string>

declare global {
  function __peachCall(
    op: 'imageRequest',
    id: number,
    source: string,
    headers: string,
    prefetch: boolean,
  ): void
  function __peachCall(op: 'abortImageRequest', id: number): void
  function __peachCall(op: 'isImageCached', source: string): boolean
  var peachImageRequestFinished: (
    id: number,
    width: number,
    height: number,
    error: string | null,
  ) => void
}

const pending = new Map<
  number,
  {
    resolve: (value: ImageSize) => void
    reject: (error: Error) => void
  }
>()
const prefetches = new Map<number, number>()
let nextRequest = 0

function request(id: number, source: string, headers: ImageHeaders, prefetch = false) {
  return new Promise<ImageSize>((resolve, reject) => {
    __peachCall('imageRequest', id, source, JSON.stringify(headers), prefetch)
    pending.set(id, { resolve, reject })
  })
}

globalThis.peachImageRequestFinished = (id, width, height, error) => {
  const entry = pending.get(id)
  if (!entry) return
  pending.delete(id)
  if (error) entry.reject(new Error(error))
  else entry.resolve({ width, height })
}

export async function getImageSize(source: string) {
  return androidImageLoader.getSize(resolveImageURL(source))
}

export const androidImageLoader = {
  getConstants: () => ({}),
  getSize: (source: string) => request(++nextRequest, source, {}),
  getSizeWithHeaders: (source: string, headers: ImageHeaders) =>
    request(++nextRequest, source, headers),
  async prefetchImage(source: string, requestId: number) {
    const id = ++nextRequest
    prefetches.set(requestId, id)
    try {
      await request(id, source, {}, true)
      return true
    } finally {
      if (prefetches.get(requestId) === id) prefetches.delete(requestId)
    }
  },
  abortRequest(requestId: number) {
    const id = prefetches.get(requestId)
    if (id === undefined) return
    __peachCall('abortImageRequest', id)
    globalThis.peachImageRequestFinished(id, 0, 0, 'Android image prefetch was cancelled')
  },
  async queryCache(sources: string[]) {
    return Object.fromEntries(
      sources
        .filter((source) => __peachCall('isImageCached', source))
        .map((source) => [source, 'memory']),
    )
  },
}

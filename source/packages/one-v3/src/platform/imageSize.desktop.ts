import { resolveImageURL } from './nativeImageSource'

declare global {
  function __peachCall(
    op: 'getImageSize',
    source: string,
  ): Promise<{
    width: number
    height: number
  }>
}

export async function getImageSize(source: string) {
  return __peachCall('getImageSize', resolveImageURL(source))
}

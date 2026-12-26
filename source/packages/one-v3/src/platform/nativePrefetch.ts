import { resolveImageURL } from './nativeImageSource'
import type { VirtualListPrefetchHint } from '../ui/virtualListTypes'

declare global {
  function __peachCall(op: 'markdownPrefetch', source: string, streaming: number): void
  function __peachCall(
    op: 'imagePrefetch',
    urls: readonly string[],
    width: number,
    height: number,
  ): void
}

export function prefetchMarkdown(source: string, streaming = false): void {
  // Windows uses the web Markdown renderer.
  if (!source || process.env.VXRN_PLATFORM === 'windows') return
  const normalized = source.includes('\r') ? source.replace(/\r\n?/g, '\n') : source
  __peachCall('markdownPrefetch', normalized.toWellFormed(), Number(streaming))
}

export function dispatchPrefetchHint(hint: VirtualListPrefetchHint | void) {
  if (!hint) return
  const { images, markdown } = hint
  if (typeof markdown === 'string') prefetchMarkdown(markdown)
  else if (markdown) for (const part of markdown) prefetchMarkdown(part)
  if (images?.length) {
    __peachCall(
      'imagePrefetch',
      images.some((url) => url.startsWith('/')) ? images.map(resolveImageURL) : images,
      hint.imageSize?.width ?? 0,
      hint.imageSize?.height ?? 0,
    )
  }
}

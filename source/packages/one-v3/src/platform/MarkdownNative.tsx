import './markdown.css'
import { NativeMarkdown } from '@one/runtime/ios/native-markdown'
import {
  memo,
  useCallback,
  useContext,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  type ComponentProps,
  type ContextType,
} from 'react'
import {
  MarkdownDocumentGallery,
  markdownDocumentGallery,
} from './markdownDocumentGallery'
import { markdownDocumentImages, markdownImageIndex } from './markdownMarkup'
import { markdownRootProps } from './markdownRoot'
import { MarkdownBlocks } from './renderMarkdownBlocks'
import { Gallery, GalleryImages } from './ui/mediaViewerContext'
import type { MarkdownProps } from './markdownTypes'
import type { MediaViewerItem } from './ui/mediaViewerTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

export type { MarkdownProps } from './markdownTypes'

declare global {
  function __peachCall(op: 'markdownPrefetch', source: string, streaming: number): void
}

export function prefetchMarkdown(source: string, streaming = false): void {
  if (!source) return
  const normalized = source.includes('\r') ? source.replace(/\r\n?/g, '\n') : source
  __peachCall('markdownPrefetch', normalized.toWellFormed(), Number(streaming))
}

type GalleryValue = NonNullable<ContextType<typeof GalleryImages>>
const noImages: readonly MediaViewerItem[] = []
type ImagePress = {
  nativeEvent: { url: string }
  zoomSource: () => string | undefined
}

function galleryItems(
  key: string,
  source: string,
  streaming: boolean,
): readonly MediaViewerItem[] {
  const images = markdownDocumentImages(source, streaming)
  return images.length
    ? images.map((image, index) => ({
        id: `${key}:${index}`,
        url: image.url,
        title: image.title,
      }))
    : noImages
}

// one rendered document shows its images in the gallery, beside the other
// documents and images in it, in document order
function JoinedMarkdown({
  gallery,
  source,
  streaming,
  ...props
}: ComponentProps<typeof NativeMarkdown> & {
  gallery: GalleryValue
  source: string
  streaming: boolean
}) {
  const id = useId()
  const node = useRef<PeachInstance>(null)
  const items = useMemo(
    () => galleryItems(id, source, streaming),
    [id, source, streaming],
  )
  const handleImagePress = useCallback(
    ({ nativeEvent, zoomSource }: ImagePress) => {
      const index = markdownImageIndex(items, nativeEvent.url)
      const image = index === -1 ? undefined : items[index]
      if (image?.id) gallery.open(image.id, zoomSource())
    },
    [gallery, items],
  )
  useLayoutEffect(() => {
    const shown = node.current
    if (shown) gallery.show(id, shown, items)
    return () => {
      if (shown) gallery.show(id, shown, [])
    }
  }, [gallery, id, items])
  return (
    <NativeMarkdown
      {...props}
      ref={node}
      enableImagePress={items.length > 0}
      onImagePress={handleImagePress}
    />
  )
}

function OwnedMarkdown({
  items,
  ...props
}: ComponentProps<typeof NativeMarkdown> & { items: readonly MediaViewerItem[] }) {
  const gallery = useContext(Gallery)
  const handleImagePress = useCallback(
    ({ nativeEvent, zoomSource }: ImagePress) => {
      const index = markdownImageIndex(items, nativeEvent.url)
      if (index !== -1) gallery?.open(index, zoomSource())
    },
    [gallery, items],
  )
  return (
    <NativeMarkdown
      {...props}
      enableImagePress={items.length > 0}
      onImagePress={handleImagePress}
    />
  )
}

export const NativeMarkdownControl = memo(function NativeMarkdownControl({
  source,
  search,
  className,
  inset,
  streaming = false,
  onLinkPress,
  renderBlock,
  allowFontScaling,
  fontScalingRamp,
  userSelect,
}: MarkdownProps & { fontScalingRamp?: 'oneBody' }) {
  const id = useId()
  const gallery = useContext(GalleryImages)
  const items = useMemo(
    () =>
      gallery || !markdownDocumentGallery
        ? noImages
        : galleryItems(id, source, streaming),
    [gallery, id, source, streaming],
  )
  const onLinkPressRef = useRef(onLinkPress)
  useLayoutEffect(() => {
    onLinkPressRef.current = onLinkPress
  })
  const hasOnLinkPress = Boolean(onLinkPress)
  const handleLinkPress = useCallback(
    (event: { nativeEvent: { url: string } }) =>
      onLinkPressRef.current?.(event.nativeEvent.url),
    [],
  )
  const renderText = useCallback(
    (chunk: string, chunkStreaming: boolean) => {
      const props = {
        markdown: chunk,
        html: true,
        allowTrailingMargin: false,
        allowFontScaling: fontScalingRamp ? allowFontScaling : undefined,
        fontScalingRamp,
        selectable: userSelect !== 'none',
        streamingAnimation: chunkStreaming,
        onLinkPress: hasOnLinkPress ? handleLinkPress : undefined,
      }
      if (gallery) {
        return (
          <JoinedMarkdown
            {...props}
            gallery={gallery}
            source={chunk}
            streaming={chunkStreaming}
          />
        )
      }
      if (items.length) return <OwnedMarkdown {...props} items={items} />
      return <NativeMarkdown {...props} enableImagePress={false} />
    },
    [
      allowFontScaling,
      fontScalingRamp,
      gallery,
      handleLinkPress,
      hasOnLinkPress,
      items,
      userSelect,
    ],
  )
  const body = (
    <div {...markdownRootProps({ className, inset, userSelect })}>
      <MarkdownBlocks
        nativeLink={onLinkPress}
        {...{ search, source, streaming, renderBlock, renderText }}
      />
    </div>
  )
  return items.length ? (
    <MarkdownDocumentGallery items={items}>{body}</MarkdownDocumentGallery>
  ) : (
    body
  )
})

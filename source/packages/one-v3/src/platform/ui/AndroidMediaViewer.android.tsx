import { androidLinking, openFile } from '@one/runtime/android/navigation'
import { useMemo, useRef } from 'react'
import { domStyle } from '../web/DomView'
import {
  Gallery,
  GalleryImages,
  useGalleryPages,
  useMediaViewerThumbnail,
} from './mediaViewerContext'
import type { MediaViewerProps, MediaViewerThumbnailProps } from './mediaViewerTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

function Frame({ items, children, onError }: MediaViewerProps) {
  const { openItem, images } = useGalleryPages(items, (index, pages) => {
    const { url } = pages[index]
    const opened = /^https?:\/\//i.test(url) ? androidLinking.open(url) : openFile(url)
    void opened.catch((error: unknown) =>
      onError?.(error instanceof Error ? error.message : String(error)),
    )
  })
  const gallery = useMemo(
    () => ({ items, sources: items.map((item) => item.id ?? item.url), open: openItem }),
    [items, openItem],
  )
  return (
    <Gallery.Provider value={gallery}>
      <GalleryImages.Provider value={images}>{children}</GalleryImages.Provider>
    </Gallery.Provider>
  )
}

function Thumbnail({
  index,
  children,
  style,
  'aria-label': label,
}: MediaViewerThumbnailProps) {
  const node = useRef<PeachInstance>(null)
  const { open, title } = useMediaViewerThumbnail(index, node)
  return (
    <button
      ref={node}
      type="button"
      aria-label={label ?? title}
      style={{
        appearance: 'none',
        padding: 0,
        border: 0,
        background: 'none',
        ...domStyle(style),
      }}
      onClick={() => open()}
    >
      {children}
    </button>
  )
}

export const MediaViewer = Object.assign(Frame, { Thumbnail })

import { useEffect, useId, useMemo, useRef, useState } from 'react'
import { QuickLook } from '../generated/Controls.native'
import { Gallery, GalleryImages, useGalleryPages } from './mediaViewerContext'
import type { MediaViewerProps } from './mediaViewerTypes'

export function MediaViewerFrame({
  items,
  children,
  onError,
  onIndexChange,
  onNativeHandle,
}: MediaViewerProps) {
  const id = useId()
  const nextRequest = useRef(0)
  const [selection, setSelection] = useState<{
    request: number
    index: number
    items: { url: string; title?: string; sourceIdentifier: string }[]
  } | null>(null)
  const { pages, openItem, images } = useGalleryPages(items, (index, pages, source) =>
    setSelection({
      request: ++nextRequest.current,
      index,
      items: pages.map((item, at) => ({
        url: item.url,
        title: item.title,
        sourceIdentifier:
          at === index && typeof source === 'string'
            ? source
            : `${id}:${item.id ?? item.url}`,
      })),
    }),
  )
  useEffect(() => {
    if (!pages.length) setSelection(null)
  }, [pages.length])
  const gallery = useMemo(() => {
    const sources = items.map((item) => `${id}:${item.id ?? item.url}`)
    if (new Set(sources).size !== sources.length)
      throw new Error('MediaViewer items need unique ids when URLs repeat')
    return { items, sources, open: openItem }
  }, [id, items, openItem])
  return (
    <Gallery.Provider value={gallery}>
      <GalleryImages.Provider value={images}>
        {children}
        {selection && (
          <QuickLook
            key={selection.request}
            items={selection.items}
            initialIndex={selection.index}
            isPresented
            onIsPresentedChange={(presented) => {
              if (!presented)
                setSelection((current) => (current === selection ? null : current))
            }}
            onError={onError}
            onIndexChange={onIndexChange}
            onNativeHandle={onNativeHandle}
          />
        )}
      </GalleryImages.Provider>
    </Gallery.Provider>
  )
}

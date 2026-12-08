import {
  createContext,
  useContext,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type RefObject,
} from 'react'
import type { MediaViewerItem } from './mediaViewerTypes'

type Source = string | HTMLImageElement
// a host node: a DOM element on the web, a renderer instance natively
type Placed = { compareDocumentPosition(other: Placed): number }
type Joined = { node: Placed; items: readonly MediaViewerItem[] }
type Thumbnail = { node: Placed; index: number }

const FOLLOWING = 4
const follows = (a: Placed, b: Placed) => (a.compareDocumentPosition(b) & FOLLOWING) !== 0

export const Gallery = createContext<{
  items: readonly MediaViewerItem[]
  sources: readonly string[]
  open(index: number, source?: Source): void
} | null>(null)

// content such as Markdown shows its images in the nearest gallery by itself,
// and each mounted thumbnail places its item, so pages follow the document
export const GalleryImages = createContext<{
  show(key: string, node: Placed, items: readonly MediaViewerItem[]): void
  place(key: string, thumbnail: Thumbnail | null): void
  open(id: string, source?: Source): void
} | null>(null)

const keyed = <T>(previous: ReadonlyMap<string, T>, key: string, value: T | null) => {
  if (!value && !previous.has(key)) return previous
  const next = new Map(previous)
  if (value) next.set(key, value)
  else next.delete(key)
  return next
}

function galleryPages(
  items: readonly MediaViewerItem[],
  joined: ReadonlyMap<string, Joined>,
  thumbnails: ReadonlyMap<string, Thumbnail>,
) {
  if (!joined.size) return { pages: items, itemPages: null }
  const groups = [...joined.values()].sort((a, b) => (follows(a.node, b.node) ? -1 : 1))
  const placed = new Map<number, Placed>()
  for (const { index, node } of thumbnails.values())
    if (!placed.has(index)) placed.set(index, node)
  const pages: MediaViewerItem[] = []
  const itemPages: number[] = []
  let next = 0
  for (let index = 0; index < items.length; index++) {
    const node = placed.get(index)
    while (node && next < groups.length && follows(groups[next].node, node))
      pages.push(...groups[next++].items)
    itemPages.push(pages.length)
    pages.push(items[index])
  }
  while (next < groups.length) pages.push(...groups[next++].items)
  return { pages, itemPages }
}

// a gallery's pages are its own items in order, with the images its content
// showed between them by document position. an item whose thumbnail is not
// mounted keeps its place among the items. open receives page indexes and the
// pages current when it is called.
export function useGalleryPages(
  items: readonly MediaViewerItem[],
  open: (page: number, pages: readonly MediaViewerItem[], source?: Source) => void,
) {
  const [joined, setJoined] = useState<ReadonlyMap<string, Joined>>(new Map())
  const [thumbnails, setThumbnails] = useState<ReadonlyMap<string, Thumbnail>>(new Map())
  const { pages, itemPages } = useMemo(
    () => galleryPages(items, joined, thumbnails),
    [items, joined, thumbnails],
  )
  const latest = useRef({ pages, itemPages, open })
  useLayoutEffect(() => {
    latest.current = { pages, itemPages, open }
  })
  const handles = useMemo(() => {
    const openPage = (page: number, source?: Source) =>
      latest.current.open(page, latest.current.pages, source)
    return {
      openItem(index: number, source?: Source) {
        openPage(latest.current.itemPages?.[index] ?? index, source)
      },
      images: {
        show(key: string, node: Placed, shown: readonly MediaViewerItem[]) {
          setJoined((previous) =>
            keyed(previous, key, shown.length ? { node, items: shown } : null),
          )
        },
        place(key: string, thumbnail: Thumbnail | null) {
          setThumbnails((previous) =>
            previous.get(key)?.node === thumbnail?.node &&
            previous.get(key)?.index === thumbnail?.index
              ? previous
              : keyed(previous, key, thumbnail),
          )
        },
        open(id: string, source?: Source) {
          const page = latest.current.pages.findIndex((item) => item.id === id)
          if (page !== -1) openPage(page, source)
        },
      },
    }
  }, [])
  return { pages, ...handles }
}

export function useMediaViewerThumbnail(index: number, node?: RefObject<Placed | null>) {
  const gallery = useContext(Gallery)
  const images = useContext(GalleryImages)
  const key = useId()
  useLayoutEffect(() => {
    const placed = node?.current
    if (!images || !placed) return
    images.place(key, { node: placed, index })
    return () => images.place(key, null)
  }, [images, index, key, node])
  if (!gallery) throw new Error('MediaViewer.Thumbnail requires a MediaViewer parent')
  if (!Number.isInteger(index) || index < 0 || index >= gallery.sources.length) {
    throw new Error('MediaViewer.Thumbnail index must name an item')
  }
  return {
    identifier: gallery.sources[index],
    title: gallery.items[index].title,
    open: (source?: Source) => gallery.open(index, source),
  }
}

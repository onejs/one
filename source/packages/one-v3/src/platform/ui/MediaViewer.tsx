import './media-viewer.css'
import { useCallback, useId, useMemo, useRef, useState } from 'react'
import { flushDOMRoots } from '../../react-runtime/flushRoots'
import {
  Gallery,
  GalleryImages,
  useGalleryPages,
  useMediaViewerThumbnail,
} from './mediaViewerContext'
import type {
  MediaViewerProps,
  MediaViewerThumbnailProps as NativeThumbnailProps,
} from './mediaViewerTypes'
import type { ComponentPropsWithoutRef, CSSProperties } from 'react'

export type MediaViewerThumbnailProps = Omit<NativeThumbnailProps, 'style'> &
  Omit<ComponentPropsWithoutRef<'button'>, 'onClick' | 'children' | 'style'> & {
    style?: CSSProperties
  }

function Frame({ items, children, onError }: MediaViewerProps) {
  const id = useId()
  const [index, setIndex] = useState<number | null>(null)
  const dialog = useRef<HTMLDialogElement>(null)
  const image = useRef<HTMLImageElement>(null)
  const thumbnail = useRef<HTMLImageElement>(null)
  const changing = useRef<ViewTransition | null>(null)
  const transitionName = `one-gallery-${id.replace(/[^\w-]/g, '-')}`

  const transition = useCallback(
    (
      from: HTMLImageElement | null,
      to: () => HTMLImageElement | null,
      update: () => void,
    ) => {
      if (changing.current) return
      if (
        !from?.isConnected ||
        !document.startViewTransition ||
        matchMedia('(prefers-reduced-motion: reduce)').matches
      ) {
        update()
        return
      }
      from.style.viewTransitionName = transitionName
      let target: HTMLImageElement | null = null
      const motion = document.startViewTransition(() => {
        from.style.viewTransitionName = ''
        update()
        target = to()
        if (target?.isConnected) target.style.viewTransitionName = transitionName
      })
      changing.current = motion
      void motion.finished.then(() => {
        if (target?.style.viewTransitionName === transitionName)
          target.style.viewTransitionName = ''
        changing.current = null
      })
    },
    [transitionName],
  )

  const { pages, openItem, images } = useGalleryPages(items, (next, _pages, source) => {
    if (!dialog.current || dialog.current.open || changing.current) return
    const origin = typeof source === 'object' ? source : null
    thumbnail.current = origin
    transition(
      origin,
      () => image.current,
      () => {
        flushDOMRoots(() => setIndex(next))
        dialog.current?.showModal()
      },
    )
  })
  const gallery = useMemo(() => {
    const sources = items.map((item) => `${id}:${item.id ?? item.url}`)
    if (new Set(sources).size !== sources.length)
      throw new Error('MediaViewer items need unique ids when URLs repeat')
    return { items, sources, open: openItem }
  }, [id, items, openItem])

  async function dismiss() {
    if (changing.current) await changing.current.finished
    if (!dialog.current?.open) return
    const origin = thumbnail.current
    const sameImage = origin?.getAttribute('src') === image.current?.getAttribute('src')
    transition(
      sameImage && origin?.isConnected ? image.current : null,
      () => origin,
      () => {
        dialog.current?.close()
        thumbnail.current = null
        setIndex(null)
      },
    )
  }

  const item = index === null ? undefined : pages[index]
  return (
    <Gallery.Provider value={gallery}>
      <GalleryImages.Provider value={images}>
        {children}
        {pages.length > 0 && (
          <dialog
            ref={dialog}
            className="one-media-viewer"
            aria-label="Image gallery"
            onCancel={(event) => {
              event.preventDefault()
              void dismiss()
            }}
            onClick={(event) => {
              if (event.target === event.currentTarget) void dismiss()
            }}
            onKeyDown={(event) => {
              if (index === null) return
              if (event.key === 'ArrowLeft' && index > 0) setIndex(index - 1)
              if (event.key === 'ArrowRight' && index < pages.length - 1)
                setIndex(index + 1)
            }}
          >
            <button
              type="button"
              className="one-media-close"
              aria-label="Close gallery"
              onClick={() => void dismiss()}
            >
              ×
            </button>
            {item && (
              <img
                ref={image}
                src={item.url}
                alt={item.title ?? ''}
                onError={() => onError?.('The image could not be loaded.')}
              />
            )}
            {index !== null && pages.length > 1 && (
              <nav aria-label="Gallery pages">
                <button
                  type="button"
                  aria-label="Previous image"
                  disabled={index === 0}
                  onClick={() => setIndex(index - 1)}
                >
                  ‹
                </button>
                <span aria-live="polite">
                  {index + 1} / {pages.length}
                </span>
                <button
                  type="button"
                  aria-label="Next image"
                  disabled={index === pages.length - 1}
                  onClick={() => setIndex(index + 1)}
                >
                  ›
                </button>
              </nav>
            )}
          </dialog>
        )}
      </GalleryImages.Provider>
    </Gallery.Provider>
  )
}

function Thumbnail({ index, children, style, ...props }: MediaViewerThumbnailProps) {
  const node = useRef<HTMLButtonElement>(null)
  const { open } = useMediaViewerThumbnail(index, node)
  return (
    <button
      {...props}
      ref={node}
      type="button"
      style={style}
      onClick={(event) => {
        event.stopPropagation()
        open(event.currentTarget.querySelector('img') ?? undefined)
      }}
    >
      {children}
    </button>
  )
}

export const MediaViewer = Object.assign(Frame, { Thumbnail })
export type { MediaViewerItem, MediaViewerProps } from './mediaViewerTypes'

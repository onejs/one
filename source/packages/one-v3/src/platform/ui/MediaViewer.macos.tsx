import {
  useCallback,
  useEffect,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ComponentPropsWithoutRef,
} from 'react'
import { style as oneStyle } from '../../style'
import {
  Gallery,
  GalleryImages,
  useGalleryPages,
  useMediaViewerThumbnail,
} from './mediaViewerContext'
import type { CSSProperties } from '../../jsx'
import type {
  MediaViewerProps,
  MediaViewerThumbnailProps as NativeThumbnailProps,
} from './mediaViewerTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

export type MediaViewerThumbnailProps = Omit<NativeThumbnailProps, 'style'> &
  Omit<ComponentPropsWithoutRef<'div'>, 'onClick' | 'children' | 'style'> & {
    style?: CSSProperties
  }

type OriginRect = { x: number; y: number; width: number; height: number }

function parseOriginRect(source?: string | HTMLImageElement): OriginRect | null {
  if (typeof source !== 'string' || !source.startsWith('{')) return null
  try {
    const parsed: unknown = JSON.parse(source)
    if (
      parsed &&
      typeof parsed === 'object' &&
      'x' in parsed &&
      'y' in parsed &&
      'width' in parsed &&
      'height' in parsed &&
      typeof parsed.x === 'number' &&
      typeof parsed.y === 'number' &&
      typeof parsed.width === 'number' &&
      typeof parsed.height === 'number' &&
      parsed.width > 0 &&
      parsed.height > 0
    ) {
      return {
        x: parsed.x,
        y: parsed.y,
        width: parsed.width,
        height: parsed.height,
      }
    }
  } catch {
    return null
  }
  return null
}

const overlayRoot = oneStyle({
  position: 'relative',
  width: '100vw',
  height: '100vh',
  boxSizing: 'border-box',
  display: 'flex',
  flexDirection: 'column',
  alignItems: 'center',
  justifyContent: 'center',
  backgroundColor: 'rgba(14, 16, 18, 0.92)',
  paddingTop: 56,
  paddingBottom: 64,
  paddingLeft: 32,
  paddingRight: 32,
})

const closeButton = oneStyle({
  position: 'absolute',
  top: 44,
  right: 20,
  zIndex: 2,
  width: 36,
  height: 36,
  borderRadius: 18,
  backgroundColor: 'rgba(255, 255, 255, 0.16)',
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
})

const closeGlyph = oneStyle({
  color: '#ffffff',
  fontSize: 22,
  lineHeight: '22px',
  fontWeight: '500',
})

const imageStage = oneStyle({
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
  width: '100%',
  height: '100%',
})

const bottomBar = oneStyle({
  position: 'absolute',
  bottom: 18,
  left: 24,
  right: 24,
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'center',
  justifyContent: 'center',
  gap: 16,
})

const navButton = oneStyle({
  width: 36,
  height: 36,
  borderRadius: 18,
  backgroundColor: 'rgba(255, 255, 255, 0.14)',
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
})

const navLabel = oneStyle({
  color: 'rgba(255, 255, 255, 0.92)',
  fontSize: 13,
  fontWeight: '600',
})

const captionText = oneStyle({
  color: 'rgba(255, 255, 255, 0.78)',
  fontSize: 13,
  marginLeft: 8,
})

const thumbnailButton = oneStyle({
  display: 'flex',
  flexGrow: 1,
  flexShrink: 1,
  padding: 0,
  borderWidth: 0,
  backgroundColor: 'transparent',
})

function Frame({ items, children, onError, onIndexChange }: MediaViewerProps) {
  const id = useId()
  const [index, setIndex] = useState<number | null>(null)
  const [entered, setEntered] = useState(false)
  const dialogRef = useRef<HTMLDialogElement>(null)
  const dismissTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null)
  const originRef = useRef<OriginRect | null>(null)
  const { pages, openItem, images } = useGalleryPages(items, (next, pages, source) => {
    if (dismissTimerRef.current) {
      clearTimeout(dismissTimerRef.current)
      dismissTimerRef.current = null
    }
    originRef.current = parseOriginRect(source)
    setIndex(Math.max(0, Math.min(pages.length - 1, next)))
    onIndexChange?.(next)
  })

  const dismiss = useCallback(() => {
    if (dismissTimerRef.current) return
    setEntered(false)
    dismissTimerRef.current = setTimeout(() => {
      dismissTimerRef.current = null
      if (dialogRef.current?.open) dialogRef.current.close()
      originRef.current = null
      setIndex(null)
    }, 160)
  }, [])

  useEffect(() => {
    return () => {
      if (dismissTimerRef.current) {
        clearTimeout(dismissTimerRef.current)
        dismissTimerRef.current = null
      }
    }
  }, [])

  const selectIndex = useCallback(
    (next: number) => {
      const clamped = Math.max(0, Math.min(pages.length - 1, next))
      setIndex(clamped)
      onIndexChange?.(clamped)
    },
    [pages.length, onIndexChange],
  )

  const open = index !== null && pages[index] !== undefined

  useLayoutEffect(() => {
    const dialog = dialogRef.current
    if (!open || !dialog) return
    if (!dialog.open) dialog.showModal()
    return () => {
      if (dialog.open) dialog.close()
    }
  }, [open])

  useEffect(() => {
    if (!open) {
      setEntered(false)
      return
    }
    const raf = requestAnimationFrame(() => {
      setEntered(true)
    })
    return () => cancelAnimationFrame(raf)
  }, [open])

  const gallery = useMemo(() => {
    const sources = items.map((item) => `${id}:${item.id ?? item.url}`)
    if (new Set(sources).size !== sources.length)
      throw new Error('MediaViewer items need unique ids when URLs repeat')
    return { items, sources, open: openItem }
  }, [id, items, openItem])

  const item = index === null ? undefined : pages[index]

  return (
    <Gallery.Provider value={gallery}>
      <GalleryImages.Provider value={images}>
        {children}
        {index !== null && item ? (
          <dialog
            ref={dialogRef}
            aria-label="Image gallery"
            data-testid="one-media-viewer-macos"
            onCancel={(event) => {
              event.preventDefault()
              dismiss()
            }}
            onKeyDown={(event) => {
              if (event.key === 'Escape') {
                event.preventDefault()
                dismiss()
              } else if (event.key === 'ArrowLeft' && index > 0) {
                event.preventDefault()
                selectIndex(index - 1)
              } else if (event.key === 'ArrowRight' && index < pages.length - 1) {
                event.preventDefault()
                selectIndex(index + 1)
              }
            }}
          >
            <div
              {...overlayRoot}
              onClick={() => dismiss()}
              style={{
                opacity: entered ? 1 : 0,
                transition: 'opacity 160ms cubic-bezier(0.22, 1, 0.36, 1)',
                pointerEvents: 'auto',
              }}
            >
              <div
                {...imageStage}
                style={{
                  transform: entered ? 'scale(1)' : 'scale(0.94)',
                  transition: 'transform 200ms cubic-bezier(0.22, 1, 0.36, 1)',
                }}
              >
                <img
                  src={item.url}
                  alt={item.title ?? ''}
                  onClick={(event) => event.stopPropagation()}
                  onError={() => onError?.('The image could not be loaded.')}
                  style={{
                    maxWidth: '100%',
                    maxHeight: '100%',
                    borderRadius: 10,
                    objectFit: 'contain',
                  }}
                />
              </div>
              <div
                {...closeButton}
                role="button"
                aria-label="Close gallery"
                onClick={(event) => {
                  event.stopPropagation()
                  dismiss()
                }}
              >
                <span {...closeGlyph}>×</span>
              </div>
              <div
                {...bottomBar}
                style={{ zIndex: 2 }}
                onClick={(event) => event.stopPropagation()}
              >
                {pages.length > 1 ? (
                  <>
                    <div
                      {...navButton}
                      role="button"
                      aria-label="Previous image"
                      aria-disabled={index === 0}
                      onClick={() => {
                        if (index > 0) selectIndex(index - 1)
                      }}
                      style={{ opacity: index === 0 ? 0.35 : 1 }}
                    >
                      <span {...closeGlyph}>‹</span>
                    </div>
                    <span {...navLabel}>{`${index + 1} / ${pages.length}`}</span>
                    <div
                      {...navButton}
                      role="button"
                      aria-label="Next image"
                      aria-disabled={index === pages.length - 1}
                      onClick={() => {
                        if (index < pages.length - 1) selectIndex(index + 1)
                      }}
                      style={{ opacity: index === pages.length - 1 ? 0.35 : 1 }}
                    >
                      <span {...closeGlyph}>›</span>
                    </div>
                  </>
                ) : null}
                {item.title ? <span {...captionText}>{item.title}</span> : null}
              </div>
            </div>
          </dialog>
        ) : null}
      </GalleryImages.Provider>
    </Gallery.Provider>
  )
}

function Thumbnail({ index, children, style, ...props }: MediaViewerThumbnailProps) {
  const node = useRef<HTMLDivElement>(null)
  const { open } = useMediaViewerThumbnail(index, node)
  return (
    <div
      {...thumbnailButton}
      role="button"
      style={style}
      {...props}
      ref={node}
      onClick={(event) => {
        event.stopPropagation()
        open()
      }}
    >
      {children}
    </div>
  )
}

export const MediaViewer = Object.assign(Frame, { Thumbnail })
export type { MediaViewerItem, MediaViewerProps } from './mediaViewerTypes'

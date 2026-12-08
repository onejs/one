import { MediaViewer } from './ui/MediaViewer'
import type { MediaViewerItem } from './ui/mediaViewerTypes'
import type { ReactNode } from 'react'

export const markdownDocumentGallery = true

export function MarkdownDocumentGallery({
  items,
  children,
}: {
  items: readonly MediaViewerItem[]
  children: ReactNode
}) {
  if (!items.length) return children
  return <MediaViewer items={items}>{children}</MediaViewer>
}

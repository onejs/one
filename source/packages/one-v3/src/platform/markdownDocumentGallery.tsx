import type { MediaViewerItem } from './ui/mediaViewerTypes'
import type { ReactNode } from 'react'

export const markdownDocumentGallery = false

export function MarkdownDocumentGallery({
  children,
}: {
  items: readonly MediaViewerItem[]
  children: ReactNode
}) {
  return children
}

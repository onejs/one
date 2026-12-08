import type { QuickLookProps } from '../generated/controlTypes'
import type { ZoomTransitionSourceProps } from '../zoom/types'
import type { ReactNode } from 'react'

export type MediaViewerItem = { id?: string; url: string; title?: string }
export type MediaViewerProps = {
  items: readonly MediaViewerItem[]
  children: ReactNode
  onError?: (message: string) => void
  onIndexChange?: (index: number) => void
  onNativeHandle?: QuickLookProps['onNativeHandle']
}
export type MediaViewerThumbnailProps = {
  index: number
  'aria-label'?: string
  style?: ZoomTransitionSourceProps['style']
  children: ReactNode
}

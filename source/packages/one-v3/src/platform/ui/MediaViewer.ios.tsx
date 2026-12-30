import { NativeZoomSource } from '@one/runtime/ios/native-zoom'
import { useRef, type ComponentPropsWithoutRef } from 'react'
import { style as oneStyle } from '../../style'
import { useMediaViewerThumbnail } from './mediaViewerContext'
import { MediaViewerFrame } from './mediaViewerFrame'
import type { MediaViewerThumbnailProps as CommonThumbnailProps } from './mediaViewerTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

export type MediaViewerThumbnailProps = CommonThumbnailProps &
  Omit<ComponentPropsWithoutRef<'button'>, 'onClick' | 'children' | 'style'>

const thumbnail = oneStyle({
  display: 'flex',
  flexGrow: 1,
  flexShrink: 1,
  padding: 0,
  borderWidth: 0,
  backgroundColor: 'transparent',
})

function Thumbnail({ index, children, style, ...props }: MediaViewerThumbnailProps) {
  const node = useRef<HTMLButtonElement>(null)
  const { identifier, open } = useMediaViewerThumbnail(index, node)
  return (
    <NativeZoomSource identifier={identifier} style={[{ display: 'flex' }, style]}>
      <button
        {...thumbnail}
        type="button"
        {...props}
        ref={node}
        onClick={(event) => {
          event.stopPropagation()
          open()
        }}
      >
        {children}
      </button>
    </NativeZoomSource>
  )
}

export const MediaViewer = Object.assign(MediaViewerFrame, { Thumbnail })
export type { MediaViewerItem, MediaViewerProps } from './mediaViewerTypes'

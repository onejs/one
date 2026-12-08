import { Platform, Pressable } from 'react-native'
import { ZoomTransitionSource } from '../zoom/index.native'
import { useMediaViewerThumbnail } from './mediaViewerContext'
import { MediaViewerFrame } from './mediaViewerFrame'
import type {
  MediaViewerProps,
  MediaViewerThumbnailProps as CommonThumbnailProps,
} from './mediaViewerTypes'
import type { PressableProps } from 'react-native'

export type MediaViewerThumbnailProps = CommonThumbnailProps &
  Omit<
    PressableProps,
    'onPress' | 'children' | 'style' | 'accessibilityRole' | 'collapsable'
  >

function Frame(props: MediaViewerProps) {
  if (Platform.OS !== 'ios') throw new Error('MediaViewer requires iOS')
  return <MediaViewerFrame {...props} />
}

function Thumbnail({
  index,
  children,
  style,
  'aria-label': label,
  ...props
}: MediaViewerThumbnailProps) {
  const { identifier, open } = useMediaViewerThumbnail(index)
  return (
    <ZoomTransitionSource identifier={identifier} style={style}>
      <Pressable
        accessibilityRole="button"
        accessibilityLabel={label}
        {...props}
        collapsable={false}
        style={{ flexGrow: 1, flexShrink: 1 }}
        onPress={() => open()}
      >
        {children}
      </Pressable>
    </ZoomTransitionSource>
  )
}

export const MediaViewer = Object.assign(Frame, { Thumbnail })
export type { MediaViewerItem, MediaViewerProps } from './mediaViewerTypes'

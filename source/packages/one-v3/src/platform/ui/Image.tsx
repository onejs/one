import { useEffect } from 'react'
import { viewAttributes } from '../viewAttributes'
import { domStyle } from '../web/DomView'
import type { ImageProps } from './imageTypes'

const OBJECT_FIT = {
  cover: 'cover',
  contain: 'contain',
  center: 'none',
  stretch: 'fill',
} as const

function imageUri(source: ImageProps['source']) {
  if (typeof source === 'number') {
    throw new Error('UI.Image expects a URL or { uri } in this build')
  }
  return typeof source === 'string' ? source : source.uri
}

// web draws an img, so no web bundle needs react-native-web. load events carry
// the same nativeEvent shapes as native.
export function Image({
  source,
  resizeMode = 'cover',
  onLoadStart,
  onLoad,
  onError,
  onLoadEnd,
  style,
  alt,
  ...props
}: ImageProps) {
  const uri = imageUri(source)

  useEffect(() => {
    onLoadStart?.()
  }, [uri])

  return (
    <img
      src={uri}
      alt={alt ?? props['aria-label'] ?? ''}
      {...viewAttributes(props)}
      draggable={false}
      style={{ display: 'block', objectFit: OBJECT_FIT[resizeMode], ...domStyle(style) }}
      onLoad={(event) => {
        const { naturalWidth: width, naturalHeight: height } = event.currentTarget
        onLoad?.({ nativeEvent: { source: { uri, width, height } } })
        onLoadEnd?.()
      }}
      onError={() => {
        onError?.({ nativeEvent: { error: `failed to load ${uri}` } })
        onLoadEnd?.()
      }}
    />
  )
}

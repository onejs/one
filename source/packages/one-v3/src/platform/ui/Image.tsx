import { useLayoutEffect, useRef } from 'react'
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

  const element = useRef<HTMLImageElement>(null)
  const request = useRef<{ uri: string; done: boolean } | null>(null)

  function finish(image?: HTMLImageElement) {
    const current = request.current
    if (!current || current.uri !== uri || current.done) return
    current.done = true
    if (image) {
      const { naturalWidth: width, naturalHeight: height } = image
      onLoad?.({ nativeEvent: { source: { uri, width, height } } })
    } else onError?.({ nativeEvent: { error: `failed to load ${uri}` } })
    onLoadEnd?.()
  }

  useLayoutEffect(() => {
    if (request.current?.uri === uri) return
    const first = !request.current
    const current = { uri, done: false }
    request.current = current
    onLoadStart?.()
    // a server-rendered image can finish before React attaches its listeners.
    const image = element.current
    if (!first || !image?.complete || !image.currentSrc) return
    if (image.naturalWidth) return finish(image)
    // a zero-width SVG and a broken image both report zero.
    const settle = (loaded: boolean) => {
      if (element.current && request.current === current)
        finish(loaded ? image : undefined)
    }
    void image.decode().then(
      () => settle(true),
      () => settle(false),
    )
  }, [uri])

  return (
    <img
      ref={onLoad || onError || onLoadEnd ? element : undefined}
      src={uri}
      alt={alt ?? props['aria-label'] ?? ''}
      {...viewAttributes(props)}
      draggable={false}
      style={{ display: 'block', objectFit: OBJECT_FIT[resizeMode], ...domStyle(style) }}
      onLoad={(event) => finish(event.currentTarget)}
      onError={() => finish()}
    />
  )
}

import { Image as NativeImage } from 'react-native'
import { nativeImageSource } from '../nativeImageSource'
import { nativeViewProps } from '../viewAttributes'
import type { ImageProps } from './imageTypes'

export type { ImageProps } from './imageTypes'

export function Image({ source, recyclingKey, ...props }: ImageProps) {
  return (
    <NativeImage
      {...nativeViewProps(props)}
      key={recyclingKey}
      source={typeof source === 'number' ? source : nativeImageSource(source)}
    />
  )
}

import NativePictureInPicture from '../specs/OneNativePictureInPictureNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import type { PictureInPictureProps } from './pictureInPictureTypes'

export type { PictureInPictureProps } from './pictureInPictureTypes'

// the children float in the system pip window and keep updating: ios renders
// them into an AVSampleBufferDisplayLayer content source. the app's
// native.app.pictureInPicture turns on the background mode it requires.
// react native android has no pip; the plain android host has its own.
export function PictureInPicture({
  active = false,
  autoEnter = false,
  onActiveChange,
  ...props
}: PictureInPictureProps) {
  return (
    <NativePictureInPicture
      {...nativeViewProps(props)}
      active={active}
      autoEnter={autoEnter}
      onNativePictureInPictureChange={({ nativeEvent }) =>
        onActiveChange?.(nativeEvent.active)
      }
    />
  )
}

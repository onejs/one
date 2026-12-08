import NativePictureInPicture from '../specs/OneNativePictureInPictureNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import type { PictureInPictureProps } from './pictureInPictureTypes'

export type { PictureInPictureProps } from './pictureInPictureTypes'

// uniform picture in picture. the children float in the system pip window
// and keep updating: ios renders them into an AVSampleBufferDisplayLayer
// content source, android shows them full-window while the activity is in
// pip mode. the app's native.app.pictureInPicture turns on the background
// mode and activity flag both platforms require.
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

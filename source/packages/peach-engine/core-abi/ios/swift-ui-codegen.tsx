import { swiftControl } from '@one/runtime/ios/native-swift-ui'
import { forwardRef, type ComponentProps } from 'react'
import { NativePager } from '../native/pager'
import { NativeReservedRegionsProvider } from '../native/reserved-regions'
import { NativeBlur, NativeEdgeFade, NativeMask } from './native-effects'
import { NativeCamera, NativePictureInPicture } from './native-one-hosts'
import { NativeSwipeActions } from './native-swipe-actions'
import type { PeachInstance } from '@one/runtime/web/react-client'

export { default as codegenNativeCommands } from '@one/runtime/native/commands'

type Host = NonNullable<ReturnType<typeof swiftControl>>

export function codegenNativeComponent(name: string) {
  if (name === 'OneNativeCamera') return NativeCamera
  if (name === 'OneNativeBlur') return NativeBlur
  if (name === 'OneNativeEdgeFade') return NativeEdgeFade
  if (name === 'OneNativeMask') return NativeMask
  if (name === 'OneNativeSwipeable') return NativeSwipeActions
  if (name === 'OneNativePager') return NativePager
  if (name === 'OneNativePictureInPicture') return NativePictureInPicture
  if (name === 'OneNativeReservedRegionsProvider') return NativeReservedRegionsProvider
  return forwardRef<PeachInstance, ComponentProps<Host>>(
    function SwiftUIComponent(props, ref) {
      const View = swiftControl(name)
      if (!View) throw new Error(`native component ${name} has no SwiftUI host`)
      return <View {...props} ref={ref} />
    },
  )
}

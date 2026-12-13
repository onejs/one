import '../react-native/native-component-registry'
import { NativeViews } from '@one/runtime/react-native/native-views'
import { Root } from 'one'
import type { NativeViewHost } from '@one/runtime/native/nativeViewContract'
import type { ComponentProps } from 'react'

export function CoreRoot({
  NativeView,
  ...props
}: ComponentProps<typeof Root> & { NativeView?: NativeViewHost }) {
  return (
    <NativeViews NativeView={NativeView}>
      <Root {...props} />
    </NativeViews>
  )
}

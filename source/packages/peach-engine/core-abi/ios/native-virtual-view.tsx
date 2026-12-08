import {
  useVirtualViewHost,
  type VirtualModeChange,
} from '@one/runtime/ios/virtual-view-host'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeView } from '@one/runtime/react-native/native-view'
import { forwardRef, useImperativeHandle, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Props = ViewProps & {
  initialHidden?: boolean
  renderState: 0 | 1 | 2
  onModeChange?: (event: {
    currentTarget: PeachInstance
    nativeEvent: VirtualModeChange
  }) => void
}
export const NativeVirtualView = forwardRef<unknown, Props>(function NativeVirtualView(
  { initialHidden = false, renderState, onModeChange, ...props },
  forwarded,
) {
  const ref = useRef<PeachInstance>(null)
  useImperativeHandle(forwarded, () => nativeRef(ref.current!))
  useVirtualViewHost(ref, initialHidden, renderState, (instance, event) =>
    onModeChange?.({ currentTarget: instance, nativeEvent: event }),
  )
  return <NativeView {...props} ref={ref} />
})

import { menuTriggerRecord } from '@one/runtime/android/menu-trigger'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { forwardRef, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Props = ViewProps & {
  contextMenuEnabled?: boolean
  onNativeMenuLongPress?: () => void
}

export const NativeMenuTrigger = forwardRef<PeachInstance, Props>(
  function NativeMenuTrigger(
    { contextMenuEnabled = true, onNativeMenuLongPress, ...props },
    ref,
  ) {
    const controller = useRef<{ send(spec: object): void }>(null)
    useLayoutEffect(() => {
      controller.current?.send(menuTriggerRecord(contextMenuEnabled ? 1 : 0))
    }, [contextMenuEnabled])
    return (
      <NativeContainer
        {...props}
        ref={ref}
        kind="menuTrigger"
        controller={controller}
        onEvent={({ event }) => {
          if (event === 'open') onNativeMenuLongPress?.()
        }}
      />
    )
  },
)

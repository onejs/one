import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer, type ContainerEvent } from '@one/runtime/ios/native-container'
import { forwardRef, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Props = ViewProps & {
  onNativeReservedRegionsChange?: (event: {
    nativeEvent: ContainerEvent['payload']
  }) => void
}

export const NativeReservedRegionsProvider = forwardRef<PeachInstance, Props>(
  function NativeReservedRegionsProvider(
    { onNativeReservedRegionsChange, ...props },
    ref,
  ) {
    const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
    useLayoutEffect(() => {
      controller.current?.send(new ContainerRecord(ContainerKind.reservedRegions))
    }, [])
    return (
      <NativeContainer
        {...props}
        ref={ref}
        kind={
          process.env.VXRN_PLATFORM === 'android'
            ? 'androidReservedRegions'
            : 'reservedRegions'
        }
        controller={controller}
        onEvent={({ event, payload }) => {
          if (event === 'onNativeReservedRegionsChange')
            onNativeReservedRegionsChange?.({ nativeEvent: payload })
        }}
      />
    )
  },
)

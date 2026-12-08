import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { ColorValue } from 'react-native'

type Props = {
  refreshing: boolean
  tintColor?: ColorValue
  titleColor?: ColorValue
  title?: string
  progressViewOffset?: number
  onRefresh?: () => void
}

export const NativeRefreshControl = forwardRef<unknown, Props>(
  function RefreshControl(props, forwarded) {
    const host = useRef<PeachInstance>(null)
    const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
    const command = useRef(0)
    const send = (refreshing: boolean) =>
      // scroll_record.h RefreshControl
      controller.current!.send(
        new ContainerRecord(ContainerKind.refreshControl)
          .flag(refreshing)
          .number(command.current)
          .color(processColor(props.tintColor))
          .color(processColor(props.titleColor))
          .string(props.title ?? '')
          .number(props.progressViewOffset ?? 0),
      )
    useImperativeHandle(forwarded, () => nativeRef(host.current!))
    useLayoutEffect(() => send(props.refreshing))
    useLayoutEffect(() =>
      registerCommands(host.current!.node, {
        setNativeRefreshing(refreshing: unknown) {
          command.current++
          send(refreshing === true)
        },
      }),
    )
    return (
      <NativeContainer
        ref={host}
        kind="refreshControl"
        controller={controller}
        style={{ position: 'absolute', width: 0, height: 0 }}
        pointerEvents="none"
        onEvent={() => props.onRefresh?.()}
      />
    )
  },
)

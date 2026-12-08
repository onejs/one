import { nativeControlColor } from '@one/runtime/android/display-records'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { ColorValue } from 'react-native'

type Props = ViewProps & {
  enabled?: boolean
  colors?: readonly ColorValue[]
  progressBackgroundColor?: ColorValue
  size?: 'default' | 'large'
  progressViewOffset?: number
  refreshing: boolean
  onRefresh?: (event: { nativeEvent: null }) => void
}

function refreshRecord({
  enabled,
  size,
  progressViewOffset,
  refreshing,
  colors,
  background,
}: {
  enabled?: boolean
  size?: Props['size']
  progressViewOffset?: number
  refreshing: boolean
  colors?: readonly ReturnType<typeof processColor>[]
  background: ReturnType<typeof processColor>
}) {
  const record = new ContainerRecord(ContainerKind.androidRefresh)
    .flag(enabled ?? true)
    .flag(size === 'large')
    .number(progressViewOffset ?? 0)
    .flag(refreshing)
    .color(nativeControlColor(background))
    .count(colors?.length ?? 0)
  for (const color of colors ?? []) record.color(nativeControlColor(color))
  return record
}

export const NativeRefreshControl = forwardRef<PeachInstance, Props>(
  function NativeRefreshControl(
    {
      enabled,
      colors,
      progressBackgroundColor,
      size,
      progressViewOffset,
      refreshing,
      onRefresh,
      ...props
    },
    ref,
  ) {
    const instance = useRef<PeachInstance>(null)
    const controller = useRef<{ send(spec: object): void }>(null)
    const spec = {
      enabled,
      size,
      progressViewOffset,
      refreshing,
      colors: colors?.map(processColor),
      background: processColor(progressBackgroundColor),
    }
    const latest = useRef(spec)
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      latest.current = spec
      controller.current?.send(refreshRecord(spec))
    })
    useLayoutEffect(() => {
      const node = instance.current!.node
      return registerCommands(node, {
        setNativeRefreshing: (value) =>
          __peachCall(
            'container',
            node,
            'refresh',
            refreshRecord({ ...latest.current, refreshing: value === true }).bytes(),
          ),
      })
    }, [])
    return (
      <NativeContainer
        {...props}
        ref={instance}
        kind="refresh"
        controller={controller}
        onEvent={({ event }) => {
          if (event === 'refresh') onRefresh?.({ nativeEvent: null })
        }}
      />
    )
  },
)

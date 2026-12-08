import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { NativeViewHost } from '@one/runtime/native/view'
import { useLayoutEffect, useRef, useState } from 'react'
import { useNativeSourceProps } from '../../../one-v3/src/platform/native-source/wireProps.native'
import type { KotlinSourceViewProps } from '../../../one-v3/src/platform/native-source/viewTypes'

export function KotlinSourceView({
  source,
  view,
  contractHash,
  props,
  wires,
}: KotlinSourceViewProps) {
  const controller = useRef<{ send(spec: object): void }>(null)
  const [size, setSize] = useState<{ width: number; height: number }>()
  const keyed = useNativeSourceProps(props, wires, true)
  useLayoutEffect(() => {
    controller.current?.send(
      new ContainerRecord(ContainerKind.androidKotlinSource)
        .string(source)
        .string(view)
        .string(contractHash)
        .string(keyed.text),
    )
  }, [source, view, contractHash, keyed.text])
  return (
    <NativeViewHost style={props.style}>
      <NativeViewHost pointerEvents="none" style={size} />
      <NativeContainer
        kind="androidKotlinSource"
        controller={controller}
        style={{ position: 'absolute', top: 0, right: 0, bottom: 0, left: 0 }}
        onEvent={({ event, payload }) => {
          if (
            event === 'onHostEvent' &&
            typeof payload.name === 'string' &&
            typeof payload.args === 'string'
          ) {
            keyed.onHostEvent({ nativeEvent: { name: payload.name, args: payload.args } })
          } else if (
            event === 'onHostSizeChange' &&
            typeof payload.width === 'number' &&
            typeof payload.height === 'number'
          ) {
            setSize({ width: payload.width, height: payload.height })
          }
        }}
      />
    </NativeViewHost>
  )
}

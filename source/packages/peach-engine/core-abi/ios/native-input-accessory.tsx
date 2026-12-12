import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { useLayoutEffect, useRef, useState } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import { NativeContainer } from '../react-native/native-container'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { ColorValue } from 'react-native'

type Props = ViewProps & { backgroundColor?: ColorValue }

export function NativeInputAccessory({
  nativeID,
  backgroundColor,
  style,
  children,
}: Props) {
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  const [visible, setVisible] = useState(false)
  useLayoutEffect(() => {
    // keyboard_record.h InputAccessory
    controller.current?.send(
      new ContainerRecord(ContainerKind.inputAccessory)
        .string(nativeID)
        .color(processColor(backgroundColor)),
    )
  }, [nativeID, backgroundColor])
  return (
    <NativeContainer
      kind="inputAccessory"
      pressKeepsFocus
      controller={controller}
      pointerEvents={visible ? 'auto' : 'none'}
      style={[style, { position: 'absolute', bottom: 0, left: 0, zIndex: 1000 }]}
      onEvent={({ payload }) => setVisible(payload.visible === true)}
    >
      {children}
    </NativeContainer>
  )
}

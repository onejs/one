import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainerHost as NativeContainer } from '@one/runtime/ios/native-container'
import { NativeMacButton } from '@one/runtime/macos/controls'
import { useLayoutEffect, useRef, type ReactNode } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'

type SurfaceProps = Pick<ViewProps, 'style' | 'testID'>
type Controller = { send(spec: ContainerRecord): void }

export function AppKitGlass({
  children,
  radius,
  interactive = false,
  ...props
}: SurfaceProps & { children: ReactNode; radius: number; interactive?: boolean }) {
  const controller = useRef<Controller>(null)
  useLayoutEffect(() => {
    controller.current?.send(
      new ContainerRecord(ContainerKind.macGlass).number(radius).flag(interactive),
    )
  }, [radius, interactive])
  return (
    <NativeContainer
      kind="macGlass"
      controller={controller}
      onEvent={ignoreEvent}
      {...props}
    >
      {children}
    </NativeContainer>
  )
}

function ignoreEvent() {}

export function AppKitGlassButton({
  label,
  systemImage,
  onPress,
  ...props
}: SurfaceProps & { label: string; systemImage: string; onPress(): void }) {
  return (
    <NativeMacButton
      {...props}
      title=""
      systemImage={systemImage}
      accessibilityRole="button"
      accessibilityLabel={label}
      onButtonPress={onPress}
      bezelStyle="glass"
      borderShape="circle"
    />
  )
}

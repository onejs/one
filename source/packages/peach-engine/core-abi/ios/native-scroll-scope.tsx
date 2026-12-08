import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { NativeView } from '@one/runtime/react-native/native-view'
import { forwardRef, useLayoutEffect, useRef, type ComponentProps } from 'react'
import type UpstreamMarker from 'react-native-screens/src/fabric/gamma/ScrollViewMarkerNativeComponent'

type Props = ComponentProps<typeof UpstreamMarker>
const EFFECTS = ['automatic', 'hard', 'soft', 'hidden'] as const

export const NativeScrollScope = forwardRef<unknown, Props>(function NativeScrollScope(
  {
    leftScrollEdgeEffect = 'automatic',
    topScrollEdgeEffect = 'automatic',
    rightScrollEdgeEffect = 'automatic',
    bottomScrollEdgeEffect = 'automatic',
    children,
    ...viewProps
  },
  ref,
) {
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  useLayoutEffect(() => {
    // scroll_record.h ScrollScope
    const out = new ContainerRecord(ContainerKind.scrollScope)
    for (const value of [
      topScrollEdgeEffect,
      rightScrollEdgeEffect,
      bottomScrollEdgeEffect,
      leftScrollEdgeEffect,
    ]) {
      const effect = EFFECTS.findIndex((name) => name === value)
      if (effect < 0) throw new Error(`scroll edge effect ${value} has no core host`)
      out.number(effect)
    }
    controller.current!.send(out)
  })
  return (
    <NativeView {...viewProps} ref={ref}>
      <NativeContainer
        kind="scrollScope"
        controller={controller}
        style={{ flex: 1 }}
        onEvent={() => {}}
      >
        {children}
      </NativeContainer>
    </NativeView>
  )
})

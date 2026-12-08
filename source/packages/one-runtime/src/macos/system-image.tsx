import {
  accessibilityAction,
  nativeAccessibility,
} from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/native/view-props'

type Props = ViewProps & {
  systemName: string
  size?: number
  fitToBounds?: boolean
  tintColor?: unknown
}

export const NativeSystemImage = forwardRef<unknown, Props>(function NativeSystemImage(
  { systemName, size = 16, fitToBounds = false, tintColor, style, ...props },
  forwarded,
) {
  const ref = useRef<PeachInstance>(null)
  useImperativeHandle(forwarded, () => nativeRef(ref.current!))
  useLayoutEffect(() => {
    __peachCall(
      'systemImage',
      ref.current!.node,
      JSON.stringify({
        systemName,
        size,
        fitToBounds,
        tintColor,
      }),
    )
  }, [systemName, size, fitToBounds, tintColor])
  return (
    <NativeLeaf
      ref={ref}
      rnStyle={style}
      accessibility={nativeAccessibility(props)}
      onAccessibilityAction={(event) => accessibilityAction(props, event.action)}
      onFrame={
        props.onLayout
          ? (event) =>
              props.onLayout?.({
                target: ref.current,
                currentTarget: ref.current,
                nativeEvent: { layout: event.frame },
              })
          : undefined
      }
    />
  )
})

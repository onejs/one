import { progressBarRecord } from '@one/runtime/android/display-records'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { forwardRef, useLayoutEffect, useRef } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { ColorValue } from 'react-native'

type Props = ViewProps & {
  animating?: boolean
  color?: ColorValue | null
  hidesWhenStopped?: boolean
  indeterminate?: boolean
  progress?: number
  size?: 'small' | 'large'
  styleAttr?: string
  typeAttr?: string
}

export const NativeProgressBar = forwardRef<PeachInstance, Props>(
  function NativeProgressBar(
    {
      animating,
      color,
      hidesWhenStopped: _hidesWhenStopped,
      indeterminate,
      progress,
      size: _size,
      styleAttr,
      typeAttr: _typeAttr,
      ...props
    },
    ref,
  ) {
    const controller = useRef<{ send(spec: object): void }>(null)
    useLayoutEffect(() => {
      controller.current?.send(
        progressBarRecord({
          animating,
          color: color == null ? null : processColor(color),
          indeterminate,
          progress,
          styleAttr,
        }),
      )
    }, [animating, color, indeterminate, progress, styleAttr])
    return (
      <NativeContainer
        {...props}
        ref={ref}
        kind="progressBar"
        controller={controller}
        onEvent={() => {}}
      />
    )
  },
)

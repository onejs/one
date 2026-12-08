import { nativeRef } from '@one/runtime/native/ref'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { ColorValue } from 'react-native'

type Props = ViewProps & {
  animating?: boolean
  hidesWhenStopped?: boolean
  size?: 'small' | 'large'
  color?: ColorValue
}

export const NativeActivityIndicator = forwardRef<PeachInstance, Props>(
  function NativeActivityIndicator(
    {
      animating = true,
      hidesWhenStopped = true,
      size = 'small',
      color = '#999999',
      style,
    },
    ref,
  ) {
    const instance = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      __peachCall(
        'activityIndicator',
        instance.current!.node,
        JSON.stringify({
          animating,
          hidesWhenStopped,
          size,
          color: processColor(color),
        }),
      )
    }, [animating, hidesWhenStopped, size, color])
    return <NativeLeaf ref={instance} rnStyle={style} />
  },
)

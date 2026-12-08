import { keyboardGestureRecord } from '@one/runtime/android/display-records'
import { sendNativeContainer } from '@one/runtime/ios/container-events'
import { PeachInstance } from '@one/runtime/web/react-client'
import { useCallback, type ComponentPropsWithoutRef } from 'react'

type KeyboardGestureAreaProps = ComponentPropsWithoutRef<'div'> & {
  enableSwipeToDismiss?: boolean
  showOnSwipeUp?: boolean
  interpolator?: 'ios' | 'linear'
  offset?: number
  pointerEvents?: 'box-none'
}

export function KeyboardGestureArea({
  enableSwipeToDismiss = true,
  showOnSwipeUp = false,
  interpolator = 'linear',
  offset = 0,
  pointerEvents,
  ...props
}: KeyboardGestureAreaProps) {
  const ref = useCallback(
    (target: HTMLDivElement | null) => {
      if (!(target instanceof PeachInstance)) return
      sendNativeContainer(
        target.node,
        'keyboardGestureArea',
        keyboardGestureRecord(
          showOnSwipeUp,
          enableSwipeToDismiss,
          interpolator === 'ios',
          pointerEvents === 'box-none',
          offset,
        ).bytes(),
      )
    },
    [enableSwipeToDismiss, showOnSwipeUp, interpolator, offset, pointerEvents],
  )
  return <div {...props} ref={ref} />
}

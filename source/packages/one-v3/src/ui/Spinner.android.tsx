import { progressBarRecord } from '@one/runtime/android/display-records'
import { processBarColor } from '@one/runtime/ios/bar-color'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { useLayoutEffect, useRef } from 'react'
import type { SpinnerProps } from './spinnerTypes'

export type { SpinnerProps, SpinnerSize } from './spinnerTypes'

export function Spinner({
  size = 'regular',
  color,
  'aria-label': label = 'Loading',
  'data-testid': testID,
}: SpinnerProps) {
  const controller = useRef<{ send(spec: object): void }>(null)
  const large = size === 'large'
  const diameter = large ? 48 : 24
  useLayoutEffect(() => {
    controller.current?.send(
      progressBarRecord({
        styleAttr: large ? 'Large' : 'Small',
        color: processBarColor(color),
      }),
    )
  }, [large, color])
  return (
    <NativeContainer
      kind="progressBar"
      controller={controller}
      style={{ width: diameter, height: diameter, flexShrink: 0 }}
      accessibilityRole="progressbar"
      accessibilityLabel={label}
      testID={testID}
      onEvent={() => {}}
    />
  )
}

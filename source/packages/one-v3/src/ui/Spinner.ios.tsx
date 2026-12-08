import { ProgressView } from '../platform/generated/Controls.native'
import type { SpinnerProps } from './spinnerTypes'
import type { ReactElement } from 'react'

// ios: the system's spinner, a SwiftUI ProgressView with no value

export type { SpinnerProps, SpinnerSize } from './spinnerTypes'

export function Spinner({
  size = 'regular',
  color,
  'aria-label': label = 'Loading',
  'data-testid': testID,
}: SpinnerProps): ReactElement {
  return (
    <ProgressView
      label={label}
      testID={testID}
      swiftStyle={{
        labelsHidden: true,
        progressViewStyle: 'circular',
        controlSize: size,
        ...(color ? { tint: color } : null),
      }}
    />
  )
}

// Direct intrinsic host elements for ActivityIndicator and ProgressBarAndroid
// backed by native peach_progress_surface via react_commit.cpp.

import type { DynamicColor, SootSimStyle } from '../../../src/engine/types'

type IndicatorColor = string | DynamicColor

export interface ActivityIndicatorProps {
  size?: 'small' | 'large' | number
  color?: IndicatorColor | null
  animating?: boolean
  hidesWhenStopped?: boolean
  style?: SootSimStyle
  testID?: string
  accessibilityLabel?: string
  [key: string]: unknown
}

type ProgressBarAndroidStyleAttr =
  | 'Horizontal'
  | 'Normal'
  | 'Small'
  | 'Large'
  | 'Inverse'
  | 'SmallInverse'
  | 'LargeInverse'

export interface ProgressBarAndroidProps {
  styleAttr?: ProgressBarAndroidStyleAttr
  indeterminate?: boolean
  progress?: number
  color?: string
  animating?: boolean
  testID?: string
  style?: SootSimStyle
  [key: string]: unknown
}

declare global {
  namespace JSX {
    interface IntrinsicElements {
      'sootsim-activity-indicator': ActivityIndicatorProps
      'sootsim-progress-bar': ProgressBarAndroidProps
    }
  }
}

declare module 'react' {
  namespace JSX {
    interface IntrinsicElements {
      'sootsim-activity-indicator': ActivityIndicatorProps
      'sootsim-progress-bar': ProgressBarAndroidProps
    }
  }
}

export const ActivityIndicator = 'sootsim-activity-indicator' as const
export const ProgressBarAndroid = 'sootsim-progress-bar' as const

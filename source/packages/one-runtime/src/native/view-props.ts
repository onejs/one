import type { ReactNode } from 'react'

export interface ViewProps {
  [key: string]: any
  style?: any
  children?: ReactNode
  onLayout?(event: {
    target: any
    currentTarget: any
    nativeEvent: { layout: { x: number; y: number; width: number; height: number } }
    [key: string]: any
  }): void
  pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only'
  testID?: string
  accessible?: boolean
  accessibilityLabel?: string
  accessibilityRole?: string
  accessibilityState?: Record<string, any>
  nativeID?: string
}

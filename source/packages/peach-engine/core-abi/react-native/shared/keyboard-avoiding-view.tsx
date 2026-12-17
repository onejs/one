import { createElement, type ReactNode } from 'react'
import type { SootSimStyle } from '../../../src/engine/types'

interface KeyboardAvoidingViewProps {
  style?: SootSimStyle
  children?: ReactNode
  behavior?: 'height' | 'position' | 'padding'
  keyboardVerticalOffset?: number
  contentContainerStyle?: SootSimStyle
  enabled?: boolean
  [key: string]: unknown
}

export function KeyboardAvoidingView({
  behavior,
  contentContainerStyle,
  children,
  ...props
}: KeyboardAvoidingViewProps) {
  return createElement(
    'sootsim-view',
    { ...props, behavior, __peachKeyboardAvoidingView: true },
    behavior === 'position'
      ? createElement('sootsim-view', { style: contentContainerStyle }, children)
      : children,
  )
}

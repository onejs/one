/// <reference path="./font-variation-settings.d.ts" />

import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  createElement,
  forwardRef,
  useContext,
  type ForwardRefExoticComponent,
  type ReactNode,
  type RefAttributes,
} from 'react'
/** @jsxRuntime classic */
/** @jsx createElement */
// perf: the style table that also has this pulls 30 react native files and 17 KB into the simulator's startup.
import processFontVariationSettings from 'react-native/Libraries/StyleSheet/processFontVariationSettings'
import { NativeViewContext } from './native-view-context'
import { TextAncestorContext } from './text-ancestor-context'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { AccessibilityState } from './view-aria-props'

declare global {
  namespace JSX {
    interface IntrinsicElements {
      'sootsim-text': { [prop: string]: unknown; children?: ReactNode }
    }
  }
}

export type PressEvent = {
  defaultPrevented: boolean
  preventDefault(): void
  stopPropagation(): void
  nativeEvent: {
    pageX: number
    pageY: number
    locationX: number
    locationY: number
    timestamp: number
    identifier: number
  }
}

export interface TextProps {
  style?: StyleProp<object>
  children?: ReactNode
  numberOfLines?: number
  ellipsizeMode?: 'head' | 'middle' | 'tail' | 'clip'
  allowFontScaling?: boolean
  maxFontSizeMultiplier?: number | null
  dynamicTypeRamp?: string
  onPress?(event: PressEvent): void
  testID?: string
  accessible?: boolean
  accessibilityLabel?: string
  accessibilityRole?: string
  accessibilityState?: AccessibilityState
  selectable?: boolean
  [key: string]: any
}

function childrenMayNestText(children: ReactNode): boolean {
  if (children == null) return false
  if (Array.isArray(children) && children.length <= 3) {
    for (const child of children) {
      if (child != null && typeof child === 'object') return true
    }
    return false
  }
  return typeof children === 'object'
}

export const Text: ForwardRefExoticComponent<TextProps & RefAttributes<unknown>> =
  forwardRef<unknown, TextProps>(function Text(props, ref) {
    const style = props.style
      ? flattenStyleObject<{
          fontVariationSettings?: string | Readonly<Record<string, number>>
        }>(props.style)
      : undefined
    const Host = useContext(NativeViewContext).Text
    const hasTextAncestor = useContext(TextAncestorContext)
    const nativeText = (
      <Host
        {...props}
        ref={ref}
        {...(style?.fontVariationSettings == null
          ? null
          : {
              style: [
                props.style,
                {
                  fontVariationSettings: processFontVariationSettings(
                    style.fontVariationSettings,
                  ),
                },
              ],
            })}
      />
    )
    if (hasTextAncestor || !childrenMayNestText(props.children)) return nativeText
    return createElement(TextAncestorContext, { value: true }, nativeText)
  })

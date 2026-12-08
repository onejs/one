import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
/** @jsxRuntime classic */
/** @jsx createElement */
import {
  createElement,
  forwardRef,
  useContext,
  type ForwardRefExoticComponent,
  type RefAttributes,
} from 'react'
import { NativeViewContext } from './native-view-context'
import { TextAncestorContext } from './text-ancestor-context'
import { TraitColorSchemeContext } from './trait-color-scheme-context'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { AndroidGestureExclusionRect } from './android-gesture-exclusion'
import type { ReactNode } from 'react'

type NativeViewHostProps = { [prop: string]: unknown; children?: ReactNode }

declare global {
  namespace JSX {
    interface IntrinsicElements {
      RCTView: NativeViewHostProps
    }
  }
}

declare module 'react' {
  namespace JSX {
    interface IntrinsicElements {
      RCTView: NativeViewHostProps
    }
  }
}

export interface CoreViewProps<Style = object> {
  __peachFabricHost?: true | number | { tag: number; props: Record<string, unknown> }
  __peachHiddenStyle?: StyleProp<object>
  __peachNativeSurfaceId?: string
  __peachNativeSurfaceOpaque?: boolean
  __peachNativeSurfaceCapture?: boolean
  __peachNativeSurfaceContent?: boolean
  __peachUIKitPopPresentation?: boolean
  style?: StyleProp<Style>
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
  accessibilityElementsHidden?: boolean
  importantForAccessibility?: 'auto' | 'yes' | 'no' | 'no-hide-descendants'
  nativeID?: string
  /** sootsim-only android compatibility API; values are local view coordinates. */
  sootsimAndroidSystemGestureExclusionRects?: readonly AndroidGestureExclusionRect[]
  hitSlop?: number | { top?: number; left?: number; bottom?: number; right?: number }
  // shell-only: when true, this view's absolute bounds are published as a
  // pointer-absorb region on `overlay.pointerState`. set this on the root
  // view of any shell-worker surface (Alert, ActionSheet, ImagePicker, …)
  // that should absorb taps before they fall through to a tenant aux
  // surface. ignored in the tenant tree — only the shell render loop
  // scans for it.
  shellOverlayRegion?: boolean
  // shell-only: exposes non-modal shell-owned chrome to shell test-bridge
  // queries without making it a pointer-absorb region. used for Android
  // system bars, which tests need to inspect but tenant touches must still
  // pass around according to normal hit-testing.
  shellTestBridgeSurface?: boolean
  // responder system (standard RN)
  onStartShouldSetResponder?: (event: any) => boolean
  onStartShouldSetResponderCapture?: (event: any) => boolean
  onMoveShouldSetResponder?: (event: any) => boolean
  onMoveShouldSetResponderCapture?: (event: any) => boolean
  onResponderGrant?: (event: any) => void
  onResponderReject?: (event: any) => void
  onResponderMove?: (event: any) => void
  onResponderRelease?: (event: any) => void
  onResponderTerminate?: (event: any) => void
  onResponderTerminationRequest?: (event: any) => boolean
}

export interface ViewProps<Style = object> extends CoreViewProps<Style> {
  [key: string]: any
}

type CompatibleViewProps = ViewProps<object>

// react native's View is a React.forwardRef component, and libraries such as
// react-native-css-interop pick how to hand it a ref from that component type.
export const View: ForwardRefExoticComponent<
  CompatibleViewProps & RefAttributes<unknown>
> = forwardRef<unknown, CompatibleViewProps>(function View(props, ref) {
  const Host = useContext(NativeViewContext).View
  const view = <Host {...props} ref={ref} />
  const style = props.style ? flattenStyleObject(props.style) : undefined
  const scheme =
    style && 'userInterfaceStyle' in style ? style.userInterfaceStyle : undefined
  const themed =
    scheme === 'light' || scheme === 'dark'
      ? createElement(TraitColorSchemeContext.Provider, { value: scheme }, view)
      : view
  return useContext(TextAncestorContext)
    ? createElement(TextAncestorContext, { value: false }, themed)
    : themed
})

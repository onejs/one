import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { I18nManager, processColor } from 'react-native'
import NativeEdgeFade from '../specs/OneNativeEdgeFadeNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import { resolveNativeProps } from './nativeProps'
import { resolveEdges, resolveRadius } from './normalize'
import type { ViewStyle } from '../../style/nativeStyleTypes'
import type { EdgeFadeProps } from './types'

// processColor answers 0xAARRGGBB for a readable color and an object for an
// opaque platform color, whose channels it cannot read
function argb(color: Parameters<typeof processColor>[0]) {
  const processed = processColor(color)
  return typeof processed === 'number' ? processed : undefined
}

export function EdgeFade(props: EdgeFadeProps) {
  const resolved = resolveEdges(props, I18nManager.isRTL)
  const {
    top: _top,
    bottom: _bottom,
    left: _left,
    right: _right,
    start: _start,
    end: _end,
    size: _size,
    curve: _curve,
    mode: _mode,
    color: _color,
    radius,
    style,
    children,
    ...viewProps
  } = props
  // borderRadius never reaches the host view: the fade integrates it as fadeRadius.
  const { borderRadius: styleRadius, ...cleanStyle } =
    flattenStyleObject<ViewStyle>(style) ?? {}
  return (
    <NativeEdgeFade
      {...nativeViewProps(viewProps)}
      {...resolveNativeProps(resolved, resolveRadius(radius, styleRadius), argb)}
      style={cleanStyle}
    >
      {children}
    </NativeEdgeFade>
  )
}

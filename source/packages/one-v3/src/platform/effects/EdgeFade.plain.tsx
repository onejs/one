import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { processBarColor } from '@one/runtime/ios/bar-color'
import NativeEdgeFade from '../specs/OneNativeEdgeFadeNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import { resolveNativeProps } from './nativeProps'
import { resolveEdges, resolveRadius } from './normalize'
import type { ColorValue, ViewStyle } from '../../style/nativeStyleTypes'
import type { EdgeFadeProps } from './types'

// system color roles have no channels to read
function argb(color: ColorValue) {
  const processed = processBarColor(color)
  return typeof processed === 'number' ? processed : undefined
}

export function EdgeFade(props: EdgeFadeProps) {
  const {
    top,
    bottom,
    left,
    right,
    start,
    end,
    size,
    curve,
    mode,
    color,
    radius,
    style,
    children,
    ...viewProps
  } = props
  const fade = resolveEdges(
    {
      top,
      bottom,
      left,
      right,
      start,
      end,
      size,
      curve,
      mode,
      color,
    },
    __peachCall('platformConstants').isRTL,
  )
  const { borderRadius, ...cleanStyle } = flattenStyleObject<ViewStyle>(style) ?? {}
  return (
    <NativeEdgeFade
      {...nativeViewProps(viewProps)}
      {...resolveNativeProps(fade, resolveRadius(radius, borderRadius), argb)}
      style={cleanStyle}
    >
      {children}
    </NativeEdgeFade>
  )
}

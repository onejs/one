import { serializeCurve } from './curves'
import { DEFAULT_CURVE, type ResolvedEdgeFade } from './normalize'
import type { ColorValue } from '../../style/nativeStyleTypes'

interface NativeEdgeFadeProps {
  fadeTop: number
  fadeBottom: number
  fadeLeft: number
  fadeRight: number
  curveTop: string
  curveBottom: string
  curveLeft: string
  curveRight: string
  fadeRadius: number
  overlay: boolean
  colorTop: number
  colorBottom: number
  colorLeft: number
  colorRight: number
}

// overlay colors reach native as signed 0xAARRGGBB. `argb` resolves a color
// the platform's way; one it cannot read (an opaque platform color) paints
// black, upstream edge-fade's default.
export function resolveNativeProps(
  resolved: ResolvedEdgeFade,
  radius: number | undefined,
  argb: (color: ColorValue) => number | undefined,
): NativeEdgeFadeProps {
  const overlay = resolved.mode === 'overlay'
  const color = (edge: ResolvedEdgeFade['top']) =>
    overlay ? (argb(edge?.color ?? resolved.color ?? 'black') ?? 0xff000000) | 0 : 0
  return {
    fadeTop: resolved.top?.size ?? 0,
    fadeBottom: resolved.bottom?.size ?? 0,
    fadeLeft: resolved.left?.size ?? 0,
    fadeRight: resolved.right?.size ?? 0,
    curveTop: serializeCurve(resolved.top?.curve ?? DEFAULT_CURVE),
    curveBottom: serializeCurve(resolved.bottom?.curve ?? DEFAULT_CURVE),
    curveLeft: serializeCurve(resolved.left?.curve ?? DEFAULT_CURVE),
    curveRight: serializeCurve(resolved.right?.curve ?? DEFAULT_CURVE),
    fadeRadius: radius ?? 0,
    overlay,
    colorTop: color(resolved.top),
    colorBottom: color(resolved.bottom),
    colorLeft: color(resolved.left),
    colorRight: color(resolved.right),
  }
}

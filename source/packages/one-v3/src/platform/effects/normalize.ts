import type { ColorValue } from '../../style/nativeStyleTypes'
import type { BlurTint } from './types'
import type { EdgeConfig, EdgeFadeCurve, EdgeFadeMode, EdgeFadeProps } from './types'

const DEFAULT_SIZE = 80
export const DEFAULT_CURVE: EdgeFadeCurve = 'smooth'

export interface ResolvedEdge {
  size: number
  curve: EdgeFadeCurve
  color?: ColorValue
}

function resolveEdge(
  prop: boolean | number | EdgeConfig | undefined,
  size: number,
  curve: EdgeFadeCurve,
): ResolvedEdge | null {
  if (!prop) return null
  if (prop === true) return { size, curve }
  if (typeof prop === 'number') return { size: prop, curve }
  if (
    typeof prop === 'object' &&
    prop !== null &&
    (prop.size != null || prop.curve != null || prop.color != null)
  ) {
    return {
      size: prop.size ?? size,
      curve: prop.curve ?? curve,
      color: prop.color,
    }
  }
  return null
}

export interface ResolvedEdgeFade {
  top: ResolvedEdge | null
  bottom: ResolvedEdge | null
  left: ResolvedEdge | null
  right: ResolvedEdge | null
  mode: EdgeFadeMode
  color?: ColorValue
}

export function resolveEdges(props: EdgeFadeProps, isRTL: boolean): ResolvedEdgeFade {
  const size = props.size ?? DEFAULT_SIZE
  const curve = props.curve ?? DEFAULT_CURVE
  // logical start/end map to physical left/right by layout direction and
  // override the physical prop on the matching side.
  const leftLogical = isRTL ? props.end : props.start
  const rightLogical = isRTL ? props.start : props.end
  const top = resolveEdge(props.top, size, curve)
  const bottom = resolveEdge(props.bottom, size, curve)
  const left = resolveEdge(leftLogical ?? props.left, size, curve)
  const right = resolveEdge(rightLogical ?? props.right, size, curve)
  const hasColor =
    props.color != null ||
    top?.color != null ||
    bottom?.color != null ||
    left?.color != null ||
    right?.color != null
  const mode: EdgeFadeMode = props.mode ?? (hasColor ? 'overlay' : 'mask')
  if (hasColor && props.mode === 'mask') {
    console.warn(
      '[EdgeFade] `color` is ignored when `mode="mask"` is set explicitly. ' +
        'either remove `color` or switch to `mode="overlay"`.',
    )
  }
  return {
    top,
    bottom,
    left,
    right,
    mode,
    color: props.color,
  }
}

/**
 * the `radius` prop is the only corner source: it feeds the native mask on
 * the mask path and a clipped container on the core overlay path, so both
 * modes round identically. `style.borderRadius` would only round the
 * wrapper without touching the fade, so it is ignored loudly.
 */
export function resolveRadius(
  radius: number | undefined,
  styleRadius: unknown,
): number | undefined {
  if (styleRadius != null) {
    console.warn(
      '[EdgeFade] `style.borderRadius` is ignored — use the `radius` prop ' +
        'instead so the corner clip integrates with the fade.',
    )
  }
  return radius
}

// style arrays merge left to right with falsy entries skipped, as StyleSheet
// does, without importing react-native so the web path stays dom only.
export function flattenStyle(style: unknown): Record<string, unknown> {
  const into: Record<string, unknown> = {}
  mergeStyle(style, into)
  return into
}

function mergeStyle(entry: unknown, into: Record<string, unknown>) {
  if (Array.isArray(entry)) for (const inner of entry) mergeStyle(inner, into)
  else if (entry && typeof entry === 'object') Object.assign(into, entry)
}

export function blurMaterial(tint: BlurTint) {
  const dark = tint === 'dark' || tint.endsWith('Dark')
  const color = dark ? '0,0,0' : '255,255,255'
  const opacity = tint.includes('UltraThin')
    ? 0.12
    : tint.includes('Thin')
      ? 0.2
      : tint.includes('Thick')
        ? 0.5
        : tint.includes('Chrome')
          ? 0.6
          : tint === 'extraLight'
            ? 0.15
            : tint === 'prominent'
              ? 0.45
              : 0.3
  const adaptive =
    !['light', 'dark', 'extraLight'].includes(tint) &&
    !tint.endsWith('Light') &&
    !tint.endsWith('Dark')
  return { color, opacity, adaptive }
}

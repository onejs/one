import { identity, multiply, type Matrix } from './record.ts'

export interface SvgViewBoxTransform {
  translateX: number
  translateY: number
  scaleX: number
  scaleY: number
}

export function normalizeTransformZero(value: number) {
  return Object.is(value, -0) ? 0 : value
}

export function resolveSvgViewBoxTransform(
  viewportWidth: number,
  viewportHeight: number,
  viewBoxX: number,
  viewBoxY: number,
  viewBoxWidth: number,
  viewBoxHeight: number,
  preserveAspectRatio: unknown,
): SvgViewBoxTransform {
  if (
    viewBoxWidth === 0 ||
    viewBoxHeight === 0 ||
    !Number.isFinite(viewportWidth) ||
    !Number.isFinite(viewportHeight) ||
    !Number.isFinite(viewBoxWidth) ||
    !Number.isFinite(viewBoxHeight)
  ) {
    return { translateX: 0, translateY: 0, scaleX: 1, scaleY: 1 }
  }

  const raw =
    typeof preserveAspectRatio === 'string' && preserveAspectRatio.trim()
      ? preserveAspectRatio.trim()
      : 'xMidYMid meet'
  const parts = raw.split(/[\s,]+/).filter(Boolean)
  const meaningfulParts = parts[0] === 'defer' ? parts.slice(1) : parts
  const align = meaningfulParts[0] ?? 'xMidYMid'

  const rawScaleX = viewportWidth / viewBoxWidth
  const rawScaleY = viewportHeight / viewBoxHeight

  if (align === 'none') {
    return {
      translateX: normalizeTransformZero(-viewBoxX * rawScaleX),
      translateY: normalizeTransformZero(-viewBoxY * rawScaleY),
      scaleX: rawScaleX,
      scaleY: rawScaleY,
    }
  }

  const meetOrSlice = meaningfulParts[1] === 'slice' ? 'slice' : 'meet'
  const scale =
    meetOrSlice === 'slice'
      ? Math.max(rawScaleX, rawScaleY)
      : Math.min(rawScaleX, rawScaleY)
  const extraX = viewportWidth - viewBoxWidth * scale
  const extraY = viewportHeight - viewBoxHeight * scale

  let alignX = 0
  if (align.startsWith('xMid')) alignX = extraX / 2
  else if (align.startsWith('xMax')) alignX = extraX

  let alignY = 0
  if (align.includes('YMid')) alignY = extraY / 2
  else if (align.includes('YMax')) alignY = extraY

  return {
    translateX: normalizeTransformZero(alignX - viewBoxX * scale),
    translateY: normalizeTransformZero(alignY - viewBoxY * scale),
    scaleX: scale,
    scaleY: scale,
  }
}

export function resolveSvgRootViewBoxTransform(
  props: Record<string, unknown>,
  viewportWidth: number,
  viewportHeight: number,
): SvgViewBoxTransform & {
  viewBoxX: number
  viewBoxY: number
  viewBoxWidth: number
  viewBoxHeight: number
} {
  let viewBoxX = 0
  let viewBoxY = 0
  let viewBoxWidth = viewportWidth
  let viewBoxHeight = viewportHeight

  if (
    typeof props.minX === 'number' &&
    Number.isFinite(props.minX) &&
    typeof props.minY === 'number' &&
    Number.isFinite(props.minY) &&
    typeof props.vbWidth === 'number' &&
    Number.isFinite(props.vbWidth) &&
    typeof props.vbHeight === 'number' &&
    Number.isFinite(props.vbHeight)
  ) {
    viewBoxX = props.minX
    viewBoxY = props.minY
    viewBoxWidth = props.vbWidth
    viewBoxHeight = props.vbHeight
  } else if (typeof props.viewBox === 'string') {
    const parts = props.viewBox
      .trim()
      .split(/[\s,]+/)
      .map(Number)
    if (
      parts.length === 4 &&
      parts.every(Number.isFinite) &&
      parts[2]! >= 0 &&
      parts[3]! >= 0
    ) {
      viewBoxX = parts[0]
      viewBoxY = parts[1]
      viewBoxWidth = parts[2]
      viewBoxHeight = parts[3]
    }
  }

  const extractedPreserveAspectRatio =
    props.meetOrSlice === 2
      ? 'none'
      : `${typeof props.align === 'string' ? props.align : 'xMidYMid'} ${
          props.meetOrSlice === 1 ? 'slice' : 'meet'
        }`

  return {
    ...resolveSvgViewBoxTransform(
      viewportWidth,
      viewportHeight,
      viewBoxX,
      viewBoxY,
      viewBoxWidth,
      viewBoxHeight,
      props.minX !== undefined ? extractedPreserveAspectRatio : props.preserveAspectRatio,
    ),
    viewBoxX,
    viewBoxY,
    viewBoxWidth,
    viewBoxHeight,
  }
}

const svgTransformNumber = '[+-]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?'
const svgTransformArguments = new RegExp(
  `^${svgTransformNumber}(?:(?:\\s*,\\s*|\\s+)${svgTransformNumber})*$`,
)
const svgTransformArity = new Map([
  ['matrix', [6]],
  ['translate', [1, 2]],
  ['scale', [1, 2]],
  ['rotate', [1, 3]],
  ['skewX', [1]],
  ['skewY', [1]],
])

export function svgTransform(value: unknown): Matrix
export function svgTransform(value: unknown, attribute: true): Matrix | undefined
export function svgTransform(value: unknown, attribute = false): Matrix | undefined {
  if (value == null) return identity
  if (
    Array.isArray(value) &&
    value.length === 6 &&
    value.every((n) => typeof n === 'number' && Number.isFinite(n))
  )
    return [value[0], value[1], value[2], value[3], value[4], value[5]]
  if (typeof value !== 'string') {
    if (attribute) return
    throw new Error('vector transform requires an SVG transform or affine matrix')
  }
  let result = identity
  let offset = 0
  const pattern = /([a-zA-Z]+)\s*\(([^)]*)\)/g
  for (const match of value.matchAll(pattern)) {
    const args = match[2]!.trim()
    const a = args.split(/[\s,]+/).map(Number)
    if (!a.every(Number.isFinite)) {
      if (attribute) return
      throw new Error('invalid vector transform')
    }
    const name = match[1]!
    if (attribute) {
      const separator = value.slice(offset, match.index)
      if (
        !(offset ? /^\s*,?\s*$/ : /^\s*$/).test(separator) ||
        !svgTransformArguments.test(args) ||
        !svgTransformArity.get(name)?.includes(a.length)
      )
        return
      offset = match.index + match[0].length
    }
    if (name === 'rotate' || name === 'skewX' || name === 'skewY')
      a[0] = ((a[0] ?? 0) * Math.PI) / 180
    result = multiply(result, svgTransformOperation(name, a))
  }
  if (attribute && (value.slice(offset).trim() || !result.every(Number.isFinite))) return
  return result
}
function svgTransformOperation(name: string, a: readonly number[]): Matrix {
  const x = a[0] ?? 0,
    y = a[1] ?? 0
  switch (name) {
    case 'matrix':
      if (a.length !== 6) throw new Error('invalid affine matrix')
      return [a[0]!, a[1]!, a[2]!, a[3]!, a[4]!, a[5]!]
    case 'translate':
      return [1, 0, 0, 1, x, y]
    case 'scale':
      return [x, 0, 0, a[1] ?? x, 0, 0]
    case 'rotate': {
      const c = Math.cos(x),
        s = Math.sin(x)
      const cx = y,
        cy = a[2] ?? 0
      return [c, s, -s, c, cx - c * cx + s * cy, cy - s * cx - c * cy]
    }
    case 'skewX':
      return [1, 0, Math.tan(x), 1, 0, 0]
    case 'skewY':
      return [1, Math.tan(x), 0, 1, 0, 0]
    default:
      throw new Error(`unsupported vector transform ${name}`)
  }
}

export function svgAspectRatio(value: unknown): readonly [number, number] {
  const aspect = typeof value === 'string' ? value : 'xMidYMid meet'
  const alignments = [
    'xMinYMin',
    'xMidYMin',
    'xMaxYMin',
    'xMinYMid',
    'xMidYMid',
    'xMaxYMid',
    'xMinYMax',
    'xMidYMax',
    'xMaxYMax',
  ]
  const align = aspect.includes('none')
    ? 0
    : alignments.findIndex((a) => aspect.includes(a)) + 1 || 5
  return [align, Number(aspect.includes('slice'))]
}

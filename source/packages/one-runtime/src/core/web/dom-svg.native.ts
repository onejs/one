import type {
  SvgAttributes,
  SvgKind,
  SvgNode,
  SvgShape,
} from '../vector/svgContentContract'

interface SvgSource {
  attributes: SvgAttributes
  nodes: SvgNode[]
  width: number
  height: number
}

declare global {
  function __peachValue(op: 'domSvgContent', source: SvgSource): Uint8Array | string
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'box',
    value: unknown,
  ): number[] | undefined
  function __peachValue(
    op: 'svgGeometry',
    cmd: 'dimension',
    value: string | number | undefined,
  ): string | number | undefined
  function __peachValue(op: 'svgGeometry', cmd: 'kind', tag: string): SvgKind
}

const svgTags = [
  'path',
  'circle',
  'rect',
  'ellipse',
  'line',
  'polyline',
  'polygon',
  'svg',
  'g',
  'defs',
  'linearGradient',
  'stop',
  'image',
  'mask',
  'clipPath',
  'use',
] as const satisfies readonly SvgKind[]
const tags: ReadonlySet<string> = new Set(svgTags)

function isShape(tag: string): tag is SvgKind {
  return tags.has(tag)
}

const viewBoxCache = new Map<string, number[] | undefined>()
const dimensionCache = new Map<string, string | number | undefined>()

export function domSvgShape(tag: string, props: SvgAttributes): SvgShape {
  return { tag, props, kind: isShape(tag) ? tag : 'defs' }
}

export function domSvgViewBox(value: unknown) {
  if (typeof value !== 'string') return undefined
  if (viewBoxCache.has(value)) return viewBoxCache.get(value)
  const parsed = __peachValue('svgGeometry', 'box', value)
  if (viewBoxCache.size < 64) viewBoxCache.set(value, parsed)
  return parsed
}

export function domSvgDimension(value: string | number | undefined) {
  if (typeof value !== 'string') return value
  if (dimensionCache.has(value)) return dimensionCache.get(value)
  const parsed = __peachValue('svgGeometry', 'dimension', value)
  if (dimensionCache.size < 64) dimensionCache.set(value, parsed)
  return parsed
}

export function domSvgContent(input: SvgSource) {
  const record = __peachValue('domSvgContent', input)
  if (typeof record === 'string') {
    if (record === 'invalid base64 image')
      throw new DOMException(record, 'InvalidCharacterError')
    throw new Error(record)
  }
  return record
}

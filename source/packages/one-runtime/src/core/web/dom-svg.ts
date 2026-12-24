import { svgAspectRatio, svgTransform } from '../vector/geometry.ts'
import { cachedSvgPathCommands } from '../vector/path-cache.ts'
import { identity, packVectorBytes, VectorOp } from '../vector/record.ts'
import type {
  SvgAttributes,
  SvgKind,
  SvgNode,
  SvgShape,
} from '../vector/svgContentContract'

export const svgTags = [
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
  'radialGradient',
  'stop',
  'image',
  'mask',
  'clipPath',
  'use',
  'symbol',
] as const satisfies readonly SvgKind[]
const tags: ReadonlySet<string> = new Set(svgTags)

function isShape(tag: string): tag is SvgKind {
  return tags.has(tag)
}

export function domSvgShape(tag: string, props: SvgAttributes): SvgShape {
  return { kind: isShape(tag) ? tag : 'defs', tag, props }
}

const viewBoxCache = new Map<string, readonly number[] | undefined>()
const dimensionCache = new Map<string, string | number | undefined>()
const DEFAULT_VIEW_BOX: readonly number[] = [0, 0, 0, 0]
const DEFAULT_ASPECT_RATIO = svgAspectRatio(undefined)

export function domSvgViewBox(value: unknown) {
  if (typeof value !== 'string') return
  if (viewBoxCache.has(value)) return viewBoxCache.get(value)
  const terms = value
    .trim()
    .split(/[\s,]+/)
    .map(Number)
  const parsed =
    terms.length === 4 && terms.every(Number.isFinite) && terms[2]! >= 0 && terms[3]! >= 0
      ? terms
      : undefined
  if (viewBoxCache.size < 64) viewBoxCache.set(value, parsed)
  return parsed
}

export function domSvgDimension(value: string | number | undefined) {
  if (typeof value !== 'string') return value
  if (dimensionCache.has(value)) return dimensionCache.get(value)
  const parsed = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(value.trim())
    ? (() => {
        const dimension = Number(value)
        return Number.isFinite(dimension) && dimension >= 0 ? dimension : undefined
      })()
    : value
  if (dimensionCache.size < 64) dimensionCache.set(value, parsed)
  return parsed
}

export function domSvgContent({
  attributes,
  nodes,
  width,
  height,
  raster,
}: {
  attributes: SvgAttributes
  nodes: SvgNode[]
  width: number
  height: number
  raster?: (source: string) => Uint8Array | undefined
}) {
  const box = domSvgViewBox(attributes.viewBox)
  if (box && (!box[2] || !box[3])) return new Uint8Array()
  const rootBox = box ?? DEFAULT_VIEW_BOX
  const rootAspect =
    attributes.preserveAspectRatio !== undefined
      ? svgAspectRatio(attributes.preserveAspectRatio)
      : DEFAULT_ASPECT_RATIO
  const words: number[] = [
    2,
    rootBox[0]!,
    rootBox[1]!,
    rootBox[2]!,
    rootBox[3]!,
    rootAspect[0]!,
    rootAspect[1]!,
    0,
    Math.max(0, width),
    Math.max(0, height),
  ]
  for (let i = 0; i < nodes.length; i++) encode(nodes[i]!)
  const out = new Float64Array(words.length)
  for (let i = 0; i < words.length; i++) out[i] = words[i]!
  return new Uint8Array(out.buffer)

  function encode(node: SvgNode) {
    if (node.styleReference === undefined) return
    const { props } = node
    const box =
      props.viewBox !== undefined
        ? (domSvgViewBox(props.viewBox) ?? DEFAULT_VIEW_BOX)
        : DEFAULT_VIEW_BOX
    const href = props.href ?? props.xlinkHref
    const encoded =
      node.kind === 'image' && typeof href === 'string'
        ? /^data:image\/[\w.+-]+;base64,(.+)$/.exec(href)?.[1]
        : undefined
    const image = encoded
      ? raster
        ? raster(encoded)
        : Uint8Array.from(atob(encoded), (byte) => byte.charCodeAt(0))
      : undefined
    let path: readonly number[] = []
    if (node.kind === 'path' && typeof props.d === 'string') {
      path = cachedSvgPathCommands(props.d)
    } else if (node.kind === 'polyline' || node.kind === 'polygon') {
      const points =
        typeof props.points === 'string' && props.points.trim()
          ? props.points
              .trim()
              .split(/[\s,]+/)
              .map(Number)
          : Array.isArray(props.points)
            ? props.points.map(Number)
            : []
      if (
        points.length >= 2 &&
        points.length % 2 === 0 &&
        points.every(Number.isFinite)
      ) {
        const commands = [VectorOp.move, 2, points[0]!, points[1]!]
        for (let i = 2; i < points.length; i += 2)
          commands.push(VectorOp.line, 2, points[i]!, points[i + 1]!)
        if (node.kind === 'polygon') commands.push(VectorOp.close, 0)
        path = commands
      }
    }
    const at = words.length
    const payload = image ? packVectorBytes(image) : path
    const transform =
      props.transform !== undefined
        ? (svgTransform(props.transform, true) ?? identity)
        : identity
    const gradient =
      props.gradientTransform !== undefined
        ? (svgTransform(props.gradientTransform, true) ?? identity)
        : identity
    const aspect =
      props.preserveAspectRatio !== undefined
        ? svgAspectRatio(props.preserveAspectRatio)
        : DEFAULT_ASPECT_RATIO
    words.push(
      0,
      node.styleReference,
      transform[0]!,
      transform[1]!,
      transform[2]!,
      transform[3]!,
      transform[4]!,
      transform[5]!,
      gradient[0]!,
      gradient[1]!,
      gradient[2]!,
      gradient[3]!,
      gradient[4]!,
      gradient[5]!,
      box[0]!,
      box[1]!,
      box[2]!,
      box[3]!,
      aspect[0]!,
      aspect[1]!,
      image?.length ?? 0,
      payload.length,
    )
    for (let i = 0; i < payload.length; i++) words.push(payload[i]!)
    for (let i = 0; i < node.children.length; i++) encode(node.children[i]!)
    words[at] = words.length - at
  }
}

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

export function domSvgViewBox(value: unknown) {
  if (typeof value !== 'string') return
  const terms = value
    .trim()
    .split(/[\s,]+/)
    .map(Number)
  if (
    terms.length !== 4 ||
    !terms.every(Number.isFinite) ||
    terms[2]! < 0 ||
    terms[3]! < 0
  )
    return
  return terms
}

export function domSvgDimension(value: string | number | undefined) {
  if (typeof value !== 'string') return value
  if (!/^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(value.trim())) return value
  const dimension = Number(value)
  if (Number.isFinite(dimension) && dimension >= 0) return dimension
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
  const words = [
    2,
    ...(box ?? [0, 0, 0, 0]),
    ...svgAspectRatio(attributes.preserveAspectRatio),
    0,
    Math.max(0, width),
    Math.max(0, height),
  ]
  for (const node of nodes) encode(node)
  return new Uint8Array(Float64Array.from(words).buffer)

  function encode(node: SvgNode) {
    if (node.styleReference === undefined) return
    const { props } = node
    const box = domSvgViewBox(props.viewBox) ?? [0, 0, 0, 0]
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
    words.push(
      0,
      node.styleReference,
      ...(svgTransform(props.transform, true) ?? identity),
      ...(svgTransform(props.gradientTransform, true) ?? identity),
      ...box,
      ...svgAspectRatio(props.preserveAspectRatio),
      image?.length ?? 0,
      payload.length,
    )
    for (const word of payload) words.push(word)
    for (const child of node.children) encode(child)
    words[at] = words.length - at
  }
}

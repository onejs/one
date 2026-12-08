import {
  validateVector,
  VectorOp,
  vectorWords,
  type VectorRecord,
} from '@one/runtime/core/vector/record'

let nextGradient = 0

const ALIGNMENTS = [
  'none',
  'xMinYMin',
  'xMidYMin',
  'xMaxYMin',
  'xMinYMid',
  'xMidYMid',
  'xMaxYMid',
  'xMinYMax',
  'xMidYMax',
  'xMaxYMax',
] as const

export type VectorSvgColor = readonly [number, number, number, number]

export type VectorSvgBrushDraft =
  | { readonly kind: 'solid'; readonly color: VectorSvgColor }
  | { readonly kind: 'url'; readonly id: string }

export interface VectorSvgStopDraft {
  readonly offset: number
  readonly color: VectorSvgColor
}

export interface VectorSvgGradientDraft {
  readonly id: string
  readonly kind: 'linear' | 'radial'
  readonly userSpace: boolean
  readonly coords: readonly number[]
  readonly matrix: readonly [number, number, number, number, number, number]
  readonly stops: VectorSvgStopDraft[]
}

export interface VectorSvgGroupDraft {
  readonly kind: 'g'
  readonly opacity: number
  readonly matrix: readonly [number, number, number, number, number, number]
  readonly filter?: string
  readonly children: VectorSvgNodeDraft[]
}

export interface VectorSvgFillPathDraft {
  readonly kind: 'fill'
  readonly d: string
  readonly brush: VectorSvgBrushDraft
  readonly evenOdd: boolean
  readonly opacity: number
}

export interface VectorSvgStrokePathDraft {
  readonly kind: 'stroke'
  readonly d: string
  readonly brush: VectorSvgBrushDraft
  readonly width: number
  readonly cap: number
  readonly join: number
  readonly miterLimit: number
  readonly opacity: number
  readonly dashOffset: number
  readonly dashArray?: readonly number[]
}

export type VectorSvgNodeDraft =
  | VectorSvgGroupDraft
  | VectorSvgFillPathDraft
  | VectorSvgStrokePathDraft

export interface VectorSvgDraft {
  readonly viewBox?: readonly [number, number, number, number]
  readonly alignment: string
  readonly slice: boolean
  readonly preserveAspectRatio: string
  readonly defs: VectorSvgGradientDraft[]
  readonly children: VectorSvgNodeDraft[]
  readonly hasUnsupportedOps: boolean
}

function walkVector(
  words: Float64Array,
  onSave: (a: Float64Array, filter: string) => void,
  onRestore: () => void,
  onSolid: (a: Float64Array) => void,
  onGrad: (radial: boolean, a: Float64Array, seq: number) => void,
  onPath: (fill: boolean, a: Float64Array, d: string) => void,
  onOther?: () => void,
): void {
  let path = ''
  for (let at = 8; at < words.length; ) {
    const op = words[at]!,
      count = words[at + 1]!,
      a = words.subarray(at + 2, at + 2 + count)
    switch (op) {
      case VectorOp.save: {
        let filter = ''
        if (count > 7) {
          const bytes = new Uint8Array(a[7]!)
          for (let i = 0; i < bytes.length; ++i)
            bytes[i] = a[8 + (i >> 2)]! >>> ((i % 4) * 8)
          filter = new TextDecoder()
            .decode(bytes)
            .replace(/drop-shadow\(([^()]*)\)/g, (_, args: string) => {
              const [x, y, support, r, g, b, alpha] = args.split(' ').map(Number)
              return `drop-shadow(${x}px ${y}px ${support! / 2}px rgb(${r! * 255} ${g! * 255} ${b! * 255} / ${alpha}))`
            })
        }
        onSave(a, filter)
        break
      }
      case VectorOp.restore:
        onRestore()
        break
      case VectorOp.begin:
        path = ''
        break
      case VectorOp.move:
        path += `M${a.join(' ')}`
        break
      case VectorOp.line:
        path += `L${a.join(' ')}`
        break
      case VectorOp.cubic:
        path += `C${a.join(' ')}`
        break
      case VectorOp.quad:
        path += `Q${a.join(' ')}`
        break
      case VectorOp.close:
        path += 'Z'
        break
      case VectorOp.solid:
        onSolid(a)
        break
      case VectorOp.linear:
      case VectorOp.radial:
        onGrad(op === VectorOp.radial, a, ++nextGradient)
        break
      case VectorOp.fill:
      case VectorOp.stroke:
        onPath(op === VectorOp.fill, a, path)
        break
      default:
        onOther?.()
        break
    }
    at += 2 + count
  }
}

export function decodeVectorSvg(
  record: VectorRecord,
  gradientPrefix = 'vector-',
): VectorSvgDraft | null {
  if (!record.length) return null
  try {
    validateVector(record)
  } catch {
    return null
  }
  const words = vectorWords(record)
  const viewBox: readonly [number, number, number, number] | undefined =
    words[3] && words[4] ? [words[1]!, words[2]!, words[3]!, words[4]!] : undefined
  const alignment = ALIGNMENTS[words[5]!] ?? 'xMidYMid'
  const slice = Boolean(words[6])
  const preserveAspectRatio = `${alignment} ${slice ? 'slice' : 'meet'}`
  const defs: VectorSvgGradientDraft[] = []
  const children: VectorSvgNodeDraft[] = []
  const stack: VectorSvgNodeDraft[][] = [children]
  let current: VectorSvgNodeDraft[] = children
  let brush: VectorSvgBrushDraft = { kind: 'solid', color: [0, 0, 0, 1] }
  let hasUnsupportedOps = false

  walkVector(
    words,
    (a, filter) => {
      const groupChildren: VectorSvgNodeDraft[] = []
      current.push({
        kind: 'g',
        opacity: a[0]!,
        matrix: [a[1]!, a[2]!, a[3]!, a[4]!, a[5]!, a[6]!],
        ...(filter ? { filter } : {}),
        children: groupChildren,
      })
      stack.push(current)
      current = groupChildren
    },
    () => {
      current = stack.pop()!
    },
    (a) => {
      brush = { kind: 'solid', color: [a[0]!, a[1]!, a[2]!, a[3]!] }
    },
    (radial, a, seq) => {
      const id = `${gradientPrefix}${seq}`
      const matrix = radial ? 7 : 5
      const stopCount = a[matrix + 6]!
      const stops: VectorSvgStopDraft[] = []
      for (let i = 0; i < stopCount; ++i) {
        const offset = matrix + 7 + i * 5
        stops.push({
          offset: a[offset]!,
          color: [a[offset + 1]!, a[offset + 2]!, a[offset + 3]!, a[offset + 4]!],
        })
      }
      defs.push({
        id,
        kind: radial ? 'radial' : 'linear',
        userSpace: Boolean(a[0]),
        coords: Array.from(a.subarray(1, matrix)),
        matrix: [
          a[matrix]!,
          a[matrix + 1]!,
          a[matrix + 2]!,
          a[matrix + 3]!,
          a[matrix + 4]!,
          a[matrix + 5]!,
        ],
        stops,
      })
      brush = { kind: 'url', id }
    },
    (fill, a, d) => {
      current.push(
        fill
          ? { kind: 'fill', d, brush, evenOdd: Boolean(a[0]), opacity: a[1]! }
          : {
              kind: 'stroke',
              d,
              brush,
              width: a[0]!,
              cap: a[1]!,
              join: a[2]!,
              miterLimit: a[3]!,
              opacity: a[4]!,
              dashOffset: a[5]!,
              ...(a.length > 6 ? { dashArray: Array.from(a.subarray(6)) } : {}),
            },
      )
    },
    () => {
      hasUnsupportedOps = true
    },
  )
  return {
    viewBox,
    alignment,
    slice,
    preserveAspectRatio,
    defs,
    children,
    hasUnsupportedOps,
  }
}

export function vectorSvg(record: VectorRecord): SVGSVGElement {
  const words = vectorWords(record)
  const el = <K extends keyof SVGElementTagNameMap>(tag: K) =>
    document.createElementNS('http://www.w3.org/2000/svg', tag)
  const svg = el('svg')
  svg.style.cssText =
    'position:absolute;inset:0;width:100%;height:100%;pointer-events:none'
  if (words[3] && words[4]) svg.setAttribute('viewBox', words.subarray(1, 5).join(' '))
  svg.setAttribute(
    'preserveAspectRatio',
    `${ALIGNMENTS[words[5]!] ?? 'xMidYMid'} ${words[6] ? 'slice' : 'meet'}`,
  )
  const defs = el('defs')
  svg.append(defs)
  let current: SVGElement = svg
  const stack: SVGElement[] = []
  let brush = 'black'
  const color = (a: ArrayLike<number>, at = 0) =>
    `rgba(${a[at]! * 255},${a[at + 1]! * 255},${a[at + 2]! * 255},${a[at + 3]})`

  walkVector(
    words,
    (a, filter) => {
      const group = el('g')
      group.setAttribute('opacity', String(a[0]))
      group.setAttribute('transform', `matrix(${a.subarray(1, 7).join(' ')})`)
      if (filter) group.style.filter = filter
      current.append(group)
      stack.push(current)
      current = group
    },
    () => {
      current = stack.pop()!
    },
    (a) => {
      brush = color(a)
    },
    (radial, a, seq) => {
      const gradient = el(radial ? 'radialGradient' : 'linearGradient')
      const names = radial
        ? ['fx', 'fy', 'cx', 'cy', 'fr', 'r']
        : ['x1', 'y1', 'x2', 'y2']
      const matrix = names.length + 1,
        id = `vector-${seq}`
      gradient.id = id
      gradient.setAttribute(
        'gradientUnits',
        a[0] ? 'userSpaceOnUse' : 'objectBoundingBox',
      )
      for (let i = 0; i < names.length; ++i)
        gradient.setAttribute(names[i]!, String(a[i + 1]))
      gradient.setAttribute(
        'gradientTransform',
        `matrix(${a.subarray(matrix, matrix + 6).join(' ')})`,
      )
      for (let i = 0; i < a[matrix + 6]!; ++i) {
        const offset = matrix + 7 + i * 5
        const stop = el('stop')
        stop.setAttribute('offset', String(a[offset]))
        stop.setAttribute('stop-color', color(a, offset + 1))
        gradient.append(stop)
      }
      defs.append(gradient)
      brush = `url(#${id})`
    },
    (fill, a, d) => {
      const shape = el('path')
      shape.setAttribute('d', d)
      if (fill) {
        shape.setAttribute('fill', brush)
        shape.setAttribute('fill-rule', a[0] ? 'evenodd' : 'nonzero')
        shape.setAttribute('fill-opacity', String(a[1]))
      } else {
        shape.setAttribute('fill', 'none')
        shape.setAttribute('stroke', brush)
        shape.setAttribute('stroke-width', String(a[0]))
        shape.setAttribute('stroke-linecap', ['butt', 'round', 'square'][a[1]!]!)
        shape.setAttribute('stroke-linejoin', ['miter', 'round', 'bevel'][a[2]!]!)
        shape.setAttribute('stroke-miterlimit', String(a[3]))
        shape.setAttribute('stroke-opacity', String(a[4]))
        shape.setAttribute('stroke-dashoffset', String(a[5]))
        if (a.length > 6) shape.setAttribute('stroke-dasharray', a.subarray(6).join(' '))
      }
      current.append(shape)
    },
  )
  return svg
}

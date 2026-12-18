export type SvgAttributes = Record<string, unknown>
export type SvgKind =
  | 'path'
  | 'circle'
  | 'rect'
  | 'ellipse'
  | 'line'
  | 'polyline'
  | 'polygon'
  | 'svg'
  | 'g'
  | 'defs'
  | 'linearGradient'
  | 'pattern'
  | 'radialGradient'
  | 'stop'
  | 'image'
  | 'mask'
  | 'clipPath'
  | 'use'
  | 'symbol'
  | 'text'
export type SvgShape = {
  kind: SvgKind
  props: SvgAttributes
  tag?: string
  styleReference?: number
}
export type SvgNode = SvgShape & { children: SvgNode[] }
export type SvgViewport = {
  props: SvgAttributes
  width: number
  height: number
  dark: boolean
}

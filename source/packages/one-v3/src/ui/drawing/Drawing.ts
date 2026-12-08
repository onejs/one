import { WebPictureRecorder } from './webContext'
import { parseColor, WebImage, WebMaskFilter, WebPaint, WebShader } from './webPaint'
import { pathFromSVG, WebPathBuilder } from './webPath'
import { WebParagraphBuilder } from './webText'
import type {
  BlurStyle,
  Color as ColorValue,
  ColorInput,
  Image,
  MaskFilter as MaskFilterValue,
  Paint as PaintValue,
  Path as PathValue,
  PathBuilder as PathBuilderValue,
  ParagraphBuilder as ParagraphBuilderValue,
  ParagraphStyle,
  PictureRecorder as PictureRecorderValue,
  Point,
  Rect,
  RRect,
  Shader as ShaderValue,
  TileMode,
} from './contract'

export {
  BlendMode,
  BlurStyle,
  ClipOp,
  FillType,
  FilterMode,
  MipmapMode,
  FontSlant,
  FontWeight,
  PaintStyle,
  StrokeCap,
  StrokeJoin,
  TextAlign,
  TileMode,
} from './contract'

export const Color = (color: ColorInput): ColorValue => parseColor(color)
export const XYWHRect = (x: number, y: number, width: number, height: number): Rect => ({
  x,
  y,
  width,
  height,
})
export const RRectXY = (rect: Rect, rx: number, ry: number): RRect => ({ rect, rx, ry })
export const Paint = (): PaintValue => new WebPaint()
export const PictureRecorder = (): PictureRecorderValue => new WebPictureRecorder()

export const Path = {
  MakeFromSVGString: (svg: string): PathValue | null => pathFromSVG(svg),
}
export const PathBuilder = {
  Make: (): PathBuilderValue => new WebPathBuilder(),
}

const colors = (values: ColorValue[]) => values.map((value) => parseColor(value))

export const ParagraphBuilder = {
  Make: (style: ParagraphStyle): ParagraphBuilderValue => new WebParagraphBuilder(style),
}

export const Shader = {
  MakeLinearGradient: (
    start: Point,
    end: Point,
    stops: ColorValue[],
    positions: number[] | null,
    _mode: TileMode,
  ): ShaderValue =>
    new WebShader({ kind: 'linear', start, end }, colors(stops), positions),
  MakeRadialGradient: (
    center: Point,
    radius: number,
    stops: ColorValue[],
    positions: number[] | null,
    _mode: TileMode,
  ): ShaderValue =>
    new WebShader({ kind: 'radial', center, radius }, colors(stops), positions),
  MakeSweepGradient: (
    cx: number,
    cy: number,
    stops: ColorValue[],
    positions: number[] | null,
    _mode: TileMode,
  ): ShaderValue =>
    new WebShader({ kind: 'sweep', center: { x: cx, y: cy } }, colors(stops), positions),
}

export const MaskFilter = {
  MakeBlur: (style: BlurStyle, sigma: number, respectCTM: boolean): MaskFilterValue =>
    new WebMaskFilter(style, sigma, respectCTM),
}

export async function loadImage(uri: string): Promise<Image> {
  const response = await fetch(uri)
  if (!response.ok)
    throw new Error(`could not load the image at ${uri}: ${response.status}`)
  return new WebImage(await createImageBitmap(await response.blob()))
}

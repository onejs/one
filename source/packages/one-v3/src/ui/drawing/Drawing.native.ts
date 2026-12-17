import { drawing } from '@one/runtime/drawing/canvas'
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

export const Color = (color: ColorInput): ColorValue => drawing.Color(color)
export const XYWHRect = (x: number, y: number, width: number, height: number): Rect =>
  drawing.XYWHRect(x, y, width, height)
export const RRectXY = (rect: Rect, rx: number, ry: number): RRect =>
  drawing.RRectXY(rect, rx, ry)
export const Paint = (): PaintValue => drawing.Paint()
export const PictureRecorder = (): PictureRecorderValue => drawing.PictureRecorder()

export const Path = {
  MakeFromSVGString: (svg: string): PathValue | null =>
    drawing.Path.MakeFromSVGString(svg),
}
export const PathBuilder = {
  Make: (): PathBuilderValue => drawing.PathBuilder.Make(),
}

export const ParagraphBuilder = {
  Make: (style: ParagraphStyle): ParagraphBuilderValue => {
    const builder = drawing.ParagraphBuilder.Make(style)
    // the native builder has no dispose; it holds only the text and styles reset releases
    return Object.assign(builder, { dispose: () => builder.reset() })
  },
}

export const Shader = {
  MakeLinearGradient: (
    start: Point,
    end: Point,
    colors: ColorValue[],
    positions: number[] | null,
    mode: TileMode,
  ): ShaderValue =>
    drawing.Shader.MakeLinearGradient(start, end, colors, positions, mode),
  MakeRadialGradient: (
    center: Point,
    radius: number,
    colors: ColorValue[],
    positions: number[] | null,
    mode: TileMode,
  ): ShaderValue =>
    drawing.Shader.MakeRadialGradient(center, radius, colors, positions, mode),
  MakeSweepGradient: (
    cx: number,
    cy: number,
    colors: ColorValue[],
    positions: number[] | null,
    mode: TileMode,
  ): ShaderValue => drawing.Shader.MakeSweepGradient(cx, cy, colors, positions, mode),
}

export const MaskFilter = {
  MakeBlur: (style: BlurStyle, sigma: number, respectCTM: boolean): MaskFilterValue =>
    drawing.MaskFilter.MakeBlur(style, sigma, respectCTM),
}

export async function loadImage(uri: string): Promise<Image> {
  const data = await drawing.Data.fromURI(uri)
  try {
    const image = drawing.Image.MakeFromEncoded(data)
    if (!image) throw new Error(`could not decode the image at ${uri}`)
    return image
  } finally {
    data.dispose()
  }
}

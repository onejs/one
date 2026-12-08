import type { PeachNode } from '@one/runtime/web/coreContract'
import type { Skia, SkPicture, SkTypeface } from 'react-native-skia'
import type * as SkiaTypes from 'react-native-skia/src/skia/types'

export type Drawing = Pick<
  typeof Skia,
  | 'Color'
  | 'Data'
  | 'FontMgr'
  | 'Image'
  | 'ImageFilter'
  | 'MaskFilter'
  | 'Matrix'
  | 'Paint'
  | 'ParagraphBuilder'
  | 'Path'
  | 'PathBuilder'
  | 'PathEffect'
  | 'PictureRecorder'
  | 'Point'
  | 'RRectXY'
  | 'RuntimeEffect'
  | 'Shader'
  | 'Surface'
  | 'Typeface'
  | 'TypefaceFontProvider'
  | 'XYWHRect'
> & {
  makeSystemTypeface(size: number, weight: number, italic: boolean): SkTypeface
}

// numeric values cross the native Skia boundary; keep the binding types compile-time only.
export const BlendMode = { Src: 1, DstIn: 6 } satisfies Partial<
  typeof SkiaTypes.BlendMode
>
export const BlurStyle = { Normal: 0 } satisfies Partial<typeof SkiaTypes.BlurStyle>
export const ClipOp = { Difference: 0, Intersect: 1 } satisfies typeof SkiaTypes.ClipOp
export const FillType = { Winding: 0, EvenOdd: 1 } satisfies Partial<
  typeof SkiaTypes.FillType
>
export const FilterMode = { Nearest: 0, Linear: 1 } satisfies Partial<
  typeof SkiaTypes.FilterMode
>
export const FontSlant = { Upright: 0, Italic: 1 } satisfies Partial<
  typeof SkiaTypes.FontSlant
>
export const FontWeight = {
  Thin: 100,
  ExtraLight: 200,
  Light: 300,
  Normal: 400,
  Medium: 500,
  SemiBold: 600,
  Bold: 700,
  ExtraBold: 800,
  Black: 900,
} satisfies Partial<typeof SkiaTypes.FontWeight>
export const FontWidth = { Normal: 5 } satisfies Partial<typeof SkiaTypes.FontWidth>
export const ImageFormat = { WEBP: 6 } satisfies Partial<typeof SkiaTypes.ImageFormat>
export const MipmapMode = { None: 0, Linear: 2 } satisfies Partial<
  typeof SkiaTypes.MipmapMode
>
export const PaintStyle = { Fill: 0, Stroke: 1 } satisfies typeof SkiaTypes.PaintStyle
export const PathOp = { Intersect: 1 } satisfies Partial<typeof SkiaTypes.PathOp>
export const SaveLayerFlag = {
  SaveLayerInitWithPrevious: 4,
  SaveLayerF16ColorType: 16,
} satisfies typeof SkiaTypes.SaveLayerFlag
export const StrokeCap = {
  Butt: 0,
  Round: 1,
  Square: 2,
} satisfies typeof SkiaTypes.StrokeCap
export const StrokeJoin = {
  Miter: 0,
  Round: 1,
  Bevel: 2,
} satisfies typeof SkiaTypes.StrokeJoin
export const TextAlign = { Left: 0, Right: 1, Center: 2 } satisfies Partial<
  typeof SkiaTypes.TextAlign
>
export const TextDecoration = {
  NoDecoration: 0,
  Underline: 1,
  LineThrough: 4,
} satisfies Partial<typeof SkiaTypes.TextDecoration>
export const TileMode = { Clamp: 0, Repeat: 1 } satisfies Partial<
  typeof SkiaTypes.TileMode
>

export type ClipOp = SkiaTypes.ClipOp
export type PaintStyle = SkiaTypes.PaintStyle
export type SaveLayerFlag = SkiaTypes.SaveLayerFlag

export type {
  SkCanvas,
  SkColor,
  SkImage,
  SkImageFilter,
  SkMatrix,
  SkPaint,
  SkPath,
  SkPathBuilder,
  SkPicture,
  SkPictureRecorder,
  SkRuntimeEffect,
  SkShader,
  SkTypeface,
  SkTypefaceFontProvider,
} from 'react-native-skia/src/skia/types'

declare global {
  function __peachCall(op: 'drawingAPI'): Drawing
  function __peachCall(op: 'drawingAttach' | 'drawingDetach', node: PeachNode): void
  function __peachCall(op: 'drawingPicture', node: PeachNode, picture: SkPicture): void
}

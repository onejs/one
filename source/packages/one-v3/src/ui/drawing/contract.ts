import type { CSSProperties } from '../../jsx'
import type { DrawingSignal } from './drawingSignal'

// the part of Skia's drawing api every host draws the same: native hosts hand
// out Skia's own objects, which satisfy these shapes, and the browser draws
// them with canvas 2d. enum values are Skia's, so native objects take them as is.

export const PaintStyle = { Fill: 0, Stroke: 1 } as const
export type PaintStyle = (typeof PaintStyle)[keyof typeof PaintStyle]
export const StrokeCap = { Butt: 0, Round: 1, Square: 2 } as const
export type StrokeCap = (typeof StrokeCap)[keyof typeof StrokeCap]
export const StrokeJoin = { Miter: 0, Round: 1, Bevel: 2 } as const
export type StrokeJoin = (typeof StrokeJoin)[keyof typeof StrokeJoin]
export const ClipOp = { Difference: 0, Intersect: 1 } as const
export type ClipOp = (typeof ClipOp)[keyof typeof ClipOp]
export const FillType = { Winding: 0, EvenOdd: 1 } as const
export type FillType = (typeof FillType)[keyof typeof FillType]
// canvas 2d gradients only clamp
export const TileMode = { Clamp: 0 } as const
export type TileMode = (typeof TileMode)[keyof typeof TileMode]
export const BlurStyle = { Normal: 0 } as const
export type BlurStyle = (typeof BlurStyle)[keyof typeof BlurStyle]
export const FilterMode = { Nearest: 0, Linear: 1 } as const
export type FilterMode = (typeof FilterMode)[keyof typeof FilterMode]
export const MipmapMode = { None: 0, Nearest: 1, Linear: 2 } as const
export type MipmapMode = (typeof MipmapMode)[keyof typeof MipmapMode]
// Skia's modes that canvas 2d composites; Clear, Dst and Modulate have no equivalent
export const BlendMode = {
  Src: 1,
  SrcOver: 3,
  DstOver: 4,
  SrcIn: 5,
  DstIn: 6,
  SrcOut: 7,
  DstOut: 8,
  SrcATop: 9,
  DstATop: 10,
  Xor: 11,
  Plus: 12,
  Screen: 14,
  Overlay: 15,
  Darken: 16,
  Lighten: 17,
  ColorDodge: 18,
  ColorBurn: 19,
  HardLight: 20,
  SoftLight: 21,
  Difference: 22,
  Exclusion: 23,
  Multiply: 24,
  Hue: 25,
  Saturation: 26,
  Color: 27,
  Luminosity: 28,
} as const
export type BlendMode = (typeof BlendMode)[keyof typeof BlendMode]

// red, green, blue and alpha from 0 to 1
export type Color = Float32Array
// a css color, 0xAARRGGBB, or a Color
export type ColorInput = string | number | Color

export interface Rect {
  readonly x: number
  readonly y: number
  readonly width: number
  readonly height: number
}
export interface RRect {
  readonly rect: Rect
  readonly rx: number
  readonly ry: number
}
export interface Point {
  readonly x: number
  readonly y: number
}

interface Disposable {
  dispose(): void
}
export interface Shader extends Disposable {}
export interface MaskFilter extends Disposable {}
export interface Picture extends Disposable {}
export interface Image extends Disposable {
  width(): number
  height(): number
}

export interface Paint extends Disposable {
  copy(): Paint
  reset(): void
  setColor(color: Color): void
  setAlphaf(alpha: number): void
  setAntiAlias(antiAlias: boolean): void
  setStyle(style: PaintStyle): void
  setStrokeWidth(width: number): void
  setStrokeCap(cap: StrokeCap): void
  setStrokeJoin(join: StrokeJoin): void
  setStrokeMiter(limit: number): void
  setBlendMode(mode: BlendMode): void
  setShader(shader: Shader | null): void
  setMaskFilter(filter: MaskFilter | null): void
}

export interface Path extends Disposable {
  copy(): Path
  getBounds(): Rect
  contains(x: number, y: number): boolean
  isEmpty(): boolean
  toSVGString(): string
}

export interface PathBuilder extends Disposable {
  moveTo(x: number, y: number): PathBuilder
  lineTo(x: number, y: number): PathBuilder
  quadTo(x1: number, y1: number, x2: number, y2: number): PathBuilder
  cubicTo(
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    x3: number,
    y3: number,
  ): PathBuilder
  arcToOval(
    oval: Rect,
    startAngleInDegrees: number,
    sweepAngleInDegrees: number,
    forceMoveTo: boolean,
  ): PathBuilder
  close(): PathBuilder
  addRect(rect: Rect, isCCW?: boolean): PathBuilder
  addOval(oval: Rect, isCCW?: boolean): PathBuilder
  addRRect(rrect: RRect, isCCW?: boolean): PathBuilder
  addCircle(x: number, y: number, r: number, isCCW?: boolean): PathBuilder
  addPath(path: Path): PathBuilder
  setFillType(fill: FillType): PathBuilder
  isEmpty(): boolean
  build(): Path
}

export interface DrawingContext {
  save(): number
  saveLayer(paint?: Paint | null, bounds?: Rect | null): number
  restore(): void
  translate(dx: number, dy: number): void
  scale(sx: number, sy: number): void
  rotate(degrees: number, rx: number, ry: number): void
  clipRect(rect: Rect, op: ClipOp, antiAlias: boolean): void
  clipRRect(rrect: RRect, op: ClipOp, antiAlias: boolean): void
  clipPath(path: Path, op: ClipOp, antiAlias: boolean): void
  clear(color: Color): void
  drawColor(color: Color): void
  drawPaint(paint: Paint): void
  drawRect(rect: Rect, paint: Paint): void
  drawRRect(rrect: RRect, paint: Paint): void
  drawOval(oval: Rect, paint: Paint): void
  drawCircle(cx: number, cy: number, radius: number, paint: Paint): void
  drawLine(x0: number, y0: number, x1: number, y1: number, paint: Paint): void
  drawArc(
    oval: Rect,
    startAngle: number,
    sweepAngle: number,
    useCenter: boolean,
    paint: Paint,
  ): void
  drawPath(path: Path, paint: Paint): void
  drawImage(image: Image, x: number, y: number, paint?: Paint | null): void
  drawImageRect(image: Image, src: Rect, dest: Rect, paint: Paint): void
  drawImageRectOptions(
    image: Image,
    src: Rect,
    dest: Rect,
    filter: FilterMode,
    mipmap: MipmapMode,
    paint?: Paint | null,
  ): void
  drawPicture(picture: Picture): void
}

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
} as const
export type FontWeight = (typeof FontWeight)[keyof typeof FontWeight]
export const FontSlant = { Upright: 0, Italic: 1, Oblique: 2 } as const
export type FontSlant = (typeof FontSlant)[keyof typeof FontSlant]
export const TextAlign = { Left: 0, Right: 1, Center: 2, Start: 4, End: 5 } as const
export type TextAlign = (typeof TextAlign)[keyof typeof TextAlign]

// Skia's paragraph defaults differ from the browser's, so a style names its color.
// a pushed style replaces the one below it rather than inheriting from it.
export interface TextStyle {
  color: Color
  fontFamilies?: string[]
  fontSize?: number
  fontStyle?: { weight?: FontWeight; slant?: FontSlant }
  heightMultiplier?: number
  letterSpacing?: number
}
export interface ParagraphStyle {
  textStyle: TextStyle
  textAlign?: TextAlign
  maxLines?: number
  ellipsis?: string
}
export interface Paragraph extends Disposable {
  layout(width: number): void
  paint(context: DrawingContext, x: number, y: number): void
  getHeight(): number
  getMaxWidth(): number
  getLongestLine(): number
  getMinIntrinsicWidth(): number
  getMaxIntrinsicWidth(): number
}
export interface ParagraphBuilder extends Disposable {
  pushStyle(style: TextStyle): ParagraphBuilder
  pop(): ParagraphBuilder
  addText(text: string): ParagraphBuilder
  build(): Paragraph
}

export interface PictureRecorder extends Disposable {
  beginRecording(bounds?: Rect): DrawingContext
  finishRecordingAsPicture(): Picture
}

export type { DrawingSignal }

export type CanvasProps = {
  width: number
  height: number
  // runs again on the next frame after any signal changes
  draw: (context: DrawingContext) => void
  signals?: readonly DrawingSignal[]
  style?: CSSProperties
}

import type { CSSProperties } from "../../jsx.js";
import type { DrawingSignal } from "./drawingSignal.js";
export declare const PaintStyle: {
    readonly Fill: 0;
    readonly Stroke: 1;
};
export type PaintStyle = (typeof PaintStyle)[keyof typeof PaintStyle];
export declare const StrokeCap: {
    readonly Butt: 0;
    readonly Round: 1;
    readonly Square: 2;
};
export type StrokeCap = (typeof StrokeCap)[keyof typeof StrokeCap];
export declare const StrokeJoin: {
    readonly Miter: 0;
    readonly Round: 1;
    readonly Bevel: 2;
};
export type StrokeJoin = (typeof StrokeJoin)[keyof typeof StrokeJoin];
export declare const ClipOp: {
    readonly Difference: 0;
    readonly Intersect: 1;
};
export type ClipOp = (typeof ClipOp)[keyof typeof ClipOp];
export declare const FillType: {
    readonly Winding: 0;
    readonly EvenOdd: 1;
};
export type FillType = (typeof FillType)[keyof typeof FillType];
export declare const TileMode: {
    readonly Clamp: 0;
};
export type TileMode = (typeof TileMode)[keyof typeof TileMode];
export declare const BlurStyle: {
    readonly Normal: 0;
};
export type BlurStyle = (typeof BlurStyle)[keyof typeof BlurStyle];
export declare const FilterMode: {
    readonly Nearest: 0;
    readonly Linear: 1;
};
export type FilterMode = (typeof FilterMode)[keyof typeof FilterMode];
export declare const MipmapMode: {
    readonly None: 0;
    readonly Nearest: 1;
    readonly Linear: 2;
};
export type MipmapMode = (typeof MipmapMode)[keyof typeof MipmapMode];
export declare const BlendMode: {
    readonly Src: 1;
    readonly SrcOver: 3;
    readonly DstOver: 4;
    readonly SrcIn: 5;
    readonly DstIn: 6;
    readonly SrcOut: 7;
    readonly DstOut: 8;
    readonly SrcATop: 9;
    readonly DstATop: 10;
    readonly Xor: 11;
    readonly Plus: 12;
    readonly Screen: 14;
    readonly Overlay: 15;
    readonly Darken: 16;
    readonly Lighten: 17;
    readonly ColorDodge: 18;
    readonly ColorBurn: 19;
    readonly HardLight: 20;
    readonly SoftLight: 21;
    readonly Difference: 22;
    readonly Exclusion: 23;
    readonly Multiply: 24;
    readonly Hue: 25;
    readonly Saturation: 26;
    readonly Color: 27;
    readonly Luminosity: 28;
};
export type BlendMode = (typeof BlendMode)[keyof typeof BlendMode];
export type Color = Float32Array;
export type ColorInput = string | number | Color;
export interface Rect {
    readonly x: number;
    readonly y: number;
    readonly width: number;
    readonly height: number;
}
export interface RRect {
    readonly rect: Rect;
    readonly rx: number;
    readonly ry: number;
}
export interface Point {
    readonly x: number;
    readonly y: number;
}
interface Disposable {
    dispose(): void;
}
export interface Shader extends Disposable {
}
export interface MaskFilter extends Disposable {
}
export interface Picture extends Disposable {
}
export interface Image extends Disposable {
    width(): number;
    height(): number;
}
export interface Paint extends Disposable {
    copy(): Paint;
    reset(): void;
    setColor(color: Color): void;
    setAlphaf(alpha: number): void;
    setAntiAlias(antiAlias: boolean): void;
    setStyle(style: PaintStyle): void;
    setStrokeWidth(width: number): void;
    setStrokeCap(cap: StrokeCap): void;
    setStrokeJoin(join: StrokeJoin): void;
    setStrokeMiter(limit: number): void;
    setBlendMode(mode: BlendMode): void;
    setShader(shader: Shader | null): void;
    setMaskFilter(filter: MaskFilter | null): void;
}
export interface Path extends Disposable {
    copy(): Path;
    getBounds(): Rect;
    contains(x: number, y: number): boolean;
    isEmpty(): boolean;
    toSVGString(): string;
}
export interface PathBuilder extends Disposable {
    moveTo(x: number, y: number): PathBuilder;
    lineTo(x: number, y: number): PathBuilder;
    quadTo(x1: number, y1: number, x2: number, y2: number): PathBuilder;
    cubicTo(x1: number, y1: number, x2: number, y2: number, x3: number, y3: number): PathBuilder;
    arcToOval(oval: Rect, startAngleInDegrees: number, sweepAngleInDegrees: number, forceMoveTo: boolean): PathBuilder;
    close(): PathBuilder;
    addRect(rect: Rect, isCCW?: boolean): PathBuilder;
    addOval(oval: Rect, isCCW?: boolean): PathBuilder;
    addRRect(rrect: RRect, isCCW?: boolean): PathBuilder;
    addCircle(x: number, y: number, r: number, isCCW?: boolean): PathBuilder;
    addPath(path: Path): PathBuilder;
    setFillType(fill: FillType): PathBuilder;
    isEmpty(): boolean;
    build(): Path;
}
export interface DrawingContext {
    save(): number;
    saveLayer(paint?: Paint | null, bounds?: Rect | null): number;
    restore(): void;
    translate(dx: number, dy: number): void;
    scale(sx: number, sy: number): void;
    rotate(degrees: number, rx: number, ry: number): void;
    clipRect(rect: Rect, op: ClipOp, antiAlias: boolean): void;
    clipRRect(rrect: RRect, op: ClipOp, antiAlias: boolean): void;
    clipPath(path: Path, op: ClipOp, antiAlias: boolean): void;
    clear(color: Color): void;
    drawColor(color: Color): void;
    drawPaint(paint: Paint): void;
    drawRect(rect: Rect, paint: Paint): void;
    drawRRect(rrect: RRect, paint: Paint): void;
    drawOval(oval: Rect, paint: Paint): void;
    drawCircle(cx: number, cy: number, radius: number, paint: Paint): void;
    drawLine(x0: number, y0: number, x1: number, y1: number, paint: Paint): void;
    drawArc(oval: Rect, startAngle: number, sweepAngle: number, useCenter: boolean, paint: Paint): void;
    drawPath(path: Path, paint: Paint): void;
    drawImage(image: Image, x: number, y: number, paint?: Paint | null): void;
    drawImageRect(image: Image, src: Rect, dest: Rect, paint: Paint): void;
    drawImageRectOptions(image: Image, src: Rect, dest: Rect, filter: FilterMode, mipmap: MipmapMode, paint?: Paint | null): void;
    drawPicture(picture: Picture): void;
}
export declare const FontWeight: {
    readonly Thin: 100;
    readonly ExtraLight: 200;
    readonly Light: 300;
    readonly Normal: 400;
    readonly Medium: 500;
    readonly SemiBold: 600;
    readonly Bold: 700;
    readonly ExtraBold: 800;
    readonly Black: 900;
};
export type FontWeight = (typeof FontWeight)[keyof typeof FontWeight];
export declare const FontSlant: {
    readonly Upright: 0;
    readonly Italic: 1;
    readonly Oblique: 2;
};
export type FontSlant = (typeof FontSlant)[keyof typeof FontSlant];
export declare const TextAlign: {
    readonly Left: 0;
    readonly Right: 1;
    readonly Center: 2;
    readonly Start: 4;
    readonly End: 5;
};
export type TextAlign = (typeof TextAlign)[keyof typeof TextAlign];
export interface TextStyle {
    color: Color;
    fontFamilies?: string[];
    fontSize?: number;
    fontStyle?: {
        weight?: FontWeight;
        slant?: FontSlant;
    };
    heightMultiplier?: number;
    letterSpacing?: number;
}
export interface ParagraphStyle {
    textStyle: TextStyle;
    textAlign?: TextAlign;
    maxLines?: number;
    ellipsis?: string;
}
export interface Paragraph extends Disposable {
    layout(width: number): void;
    paint(context: DrawingContext, x: number, y: number): void;
    getHeight(): number;
    getMaxWidth(): number;
    getLongestLine(): number;
    getMinIntrinsicWidth(): number;
    getMaxIntrinsicWidth(): number;
}
export interface ParagraphBuilder extends Disposable {
    pushStyle(style: TextStyle): ParagraphBuilder;
    pop(): ParagraphBuilder;
    addText(text: string): ParagraphBuilder;
    build(): Paragraph;
}
export interface PictureRecorder extends Disposable {
    beginRecording(bounds?: Rect): DrawingContext;
    finishRecordingAsPicture(): Picture;
}
export type { DrawingSignal };
export type CanvasProps = {
    width: number;
    height: number;
    draw: (context: DrawingContext) => void;
    signals?: readonly DrawingSignal[];
    style?: CSSProperties;
};

import type { BlurStyle, Color as ColorValue, ColorInput, Image, MaskFilter as MaskFilterValue, Paint as PaintValue, Path as PathValue, PathBuilder as PathBuilderValue, ParagraphBuilder as ParagraphBuilderValue, ParagraphStyle, PictureRecorder as PictureRecorderValue, Point, Rect, RRect, Shader as ShaderValue, TileMode } from "./contract.js";
export { BlendMode, BlurStyle, ClipOp, FillType, FilterMode, MipmapMode, FontSlant, FontWeight, PaintStyle, StrokeCap, StrokeJoin, TextAlign, TileMode, } from "./contract.js";
export declare const Color: (color: ColorInput) => ColorValue;
export declare const XYWHRect: (x: number, y: number, width: number, height: number) => Rect;
export declare const RRectXY: (rect: Rect, rx: number, ry: number) => RRect;
export declare const Paint: () => PaintValue;
export declare const PictureRecorder: () => PictureRecorderValue;
export declare const Path: {
    MakeFromSVGString: (svg: string) => PathValue | null;
};
export declare const PathBuilder: {
    Make: () => PathBuilderValue;
};
export declare const ParagraphBuilder: {
    Make: (style: ParagraphStyle) => ParagraphBuilderValue;
};
export declare const Shader: {
    MakeLinearGradient: (start: Point, end: Point, stops: ColorValue[], positions: number[] | null, _mode: TileMode) => ShaderValue;
    MakeRadialGradient: (center: Point, radius: number, stops: ColorValue[], positions: number[] | null, _mode: TileMode) => ShaderValue;
    MakeSweepGradient: (cx: number, cy: number, stops: ColorValue[], positions: number[] | null, _mode: TileMode) => ShaderValue;
};
export declare const MaskFilter: {
    MakeBlur: (style: BlurStyle, sigma: number, respectCTM: boolean) => MaskFilterValue;
};
export declare function loadImage(uri: string): Promise<Image>;

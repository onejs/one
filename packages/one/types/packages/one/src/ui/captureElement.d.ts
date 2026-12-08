import type { Rect } from "./drawing/contract.js";
export type CaptureElementOptions = {
    readonly rect?: Rect;
    readonly maxDimension?: number;
};
export type ElementCapture = {
    readonly image: ImageBitmap;
    readonly bounds: Rect;
};
export declare function captureElement(_element: Element, _options?: CaptureElementOptions): Promise<ElementCapture | null>;

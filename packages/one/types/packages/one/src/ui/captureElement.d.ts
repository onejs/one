import type { Rect } from "./drawing/contract.js";
export type CaptureElementOptions = {
    readonly rect?: Rect;
    readonly maxDimension?: number;
};
export type ElementCapture = {
    readonly image: {
        readonly width: number;
        readonly height: number;
        close(): void;
    };
    readonly bounds: Rect;
};
export declare function captureElement(_element: Element, _options?: CaptureElementOptions): Promise<ElementCapture | null>;

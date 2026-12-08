import type { ImageTransformOptions, ImageTransformResult } from "./contracts.js";
export type { ImageCrop, OneImageFlip as ImageFlip, OneImageFormat as ImageFormat, ImageResize, ImageTransformResult, } from "./contracts.js";
export type ImageManipulatorOptions = Omit<ImageTransformOptions, 'format'> & {
    format?: ImageTransformOptions['format'];
};
declare function transform(uri: string, options?: ImageManipulatorOptions): Promise<ImageTransformResult>;
export declare const ImageManipulator: Readonly<{
    transform: typeof transform;
}>;

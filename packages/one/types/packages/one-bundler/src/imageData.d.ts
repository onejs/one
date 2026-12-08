import { type CompilerPlugin } from "./types.js";
import type { ImageData } from "../../one/src/imageDataContract.js";
export type { ImageData, ImageMeta } from "../../one/src/imageDataContract.js";
export declare function getImageData(filePath: string): Promise<ImageData>;
export declare function imageData(root: string, publicDir: string, basePath?: string): CompilerPlugin;

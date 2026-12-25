import { AssetStore, type AssetOptions } from "../assets.js";
import type { Vec2Tuple } from "../math.js";
import type { TextureFormat } from "./texture.js";
export type RenderTargetOptions = {
    size?: Vec2Tuple;
    scale?: number;
    hdr?: boolean;
    depth?: boolean;
    mipmaps?: boolean;
    format?: TextureFormat;
};
type TargetDescriptor = Required<Omit<RenderTargetOptions, 'size' | 'format'>> & Pick<RenderTargetOptions, 'size' | 'format'>;
export declare const renderTargetStore: AssetStore<TargetDescriptor>;
export declare function renderTarget(options?: RenderTargetOptions & AssetOptions): number;
export {};

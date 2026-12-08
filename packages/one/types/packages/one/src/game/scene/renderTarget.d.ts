import { AssetStore, type AssetOptions } from "../assets.js";
import type { Vec2Tuple } from "../math.js";
export type RenderTargetOptions = {
    size?: Vec2Tuple;
    scale?: number;
    hdr?: boolean;
    depth?: boolean;
    mipmaps?: boolean;
};
type TargetDescriptor = Required<Omit<RenderTargetOptions, 'size'>> & {
    size?: Vec2Tuple;
};
export declare const renderTargetStore: AssetStore<TargetDescriptor>;
export declare function renderTarget(options?: RenderTargetOptions & AssetOptions): number;
export {};

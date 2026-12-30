import { type MaterialOptions } from "./components.js";
import type { AssetOptions } from "../assets.js";
import type { Vec4Tuple } from "../math.js";
import type { TgpuFn } from 'typegpu';
type SurfaceOptions = Omit<MaterialOptions, 'alpha' | 'depthWrite' | 'shading'>;
type WaterOptions = SurfaceOptions & {
    liquid?: TgpuFn;
};
type OceanOptions = WaterOptions & {
    ocean?: TgpuFn;
};
type VolumeOptions = Pick<SurfaceOptions, 'color' | 'doubleSided' | 'sort' | 'vertex'> & {
    alpha?: 'blend' | 'premultiplied' | 'add';
    volume: TgpuFn;
};
export type DecalOptions = Omit<MaterialOptions, 'depthWrite' | 'doubleSided' | 'transmission'> & {
    angleFade?: number;
    edgeFade?: number;
};
export declare function water(options?: WaterOptions, asset?: AssetOptions): number;
export declare function ocean({ ocean, ...options }?: OceanOptions, asset?: AssetOptions): number;
export declare function volume({ volume, alpha, ...options }: VolumeOptions, asset?: AssetOptions): number;
export declare function decal({ angleFade, edgeFade, ...options }?: DecalOptions, asset?: AssetOptions): number;
export declare function decalMesh(): number;
export declare function Decal(options: {
    material: number;
    color?: Vec4Tuple;
    emissive?: number;
    custom?: Vec4Tuple;
}): import("../index.js").Bundle;
export {};

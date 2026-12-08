import { type MaterialOptions } from "./components.js";
import type { AssetOptions } from "../assets.js";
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
export declare function water(options?: WaterOptions, asset?: AssetOptions): number;
export declare function ocean({ ocean, ...options }?: OceanOptions, asset?: AssetOptions): number;
export declare function volume({ volume, alpha, ...options }: VolumeOptions, asset?: AssetOptions): number;
export {};

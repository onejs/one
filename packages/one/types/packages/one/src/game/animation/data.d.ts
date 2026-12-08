import { AssetStore } from "../assets.js";
import type { Vec3Tuple, Vec4Tuple } from "../math.js";
type Samples = readonly number[] | Float32Array;
export type AnimationTrack = {
    readonly node: number;
    readonly path: 'translation' | 'rotation' | 'scale';
    readonly times: Samples;
    readonly values: Samples;
    readonly interpolation?: 'linear' | 'step' | 'cubicSpline';
};
export type SkeletonNode = {
    readonly parent?: number;
    readonly translation?: Vec3Tuple;
    readonly rotation?: Vec4Tuple;
    readonly scale?: Vec3Tuple;
};
export type SkeletonData = {
    readonly nodes: readonly SkeletonNode[];
    readonly joints?: readonly number[];
    readonly inverseBindMatrices?: Samples;
};
export declare const clips: AssetStore<Uint32Array<ArrayBufferLike>>;
export declare const skeletons: AssetStore<Uint32Array<ArrayBufferLike>>;
export declare function encodeClip(tracks: readonly AnimationTrack[]): Uint32Array<ArrayBuffer>;
export declare function encodeSkeleton({ nodes, joints, inverseBindMatrices }: SkeletonData): Uint32Array<ArrayBuffer>;
export {};

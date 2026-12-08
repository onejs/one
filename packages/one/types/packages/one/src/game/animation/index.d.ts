import { type AnimationTrack, type SkeletonData } from "./data.js";
import type { AssetOptions } from "../assets.js";
export { Blend, Player, Skin } from "./playback.js";
export type { AnimationTrack, SkeletonData, SkeletonNode } from "./data.js";
type ClipInput = readonly AnimationTrack[] | {
    glb: ArrayBuffer;
    animation?: string | number;
};
export declare function clip(source: ClipInput | (() => Promise<ClipInput>), options?: AssetOptions): number;
export declare function skeleton(data: SkeletonData, options?: AssetOptions): number;

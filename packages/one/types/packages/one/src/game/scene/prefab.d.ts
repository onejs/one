import { type AssetOptions } from "../assets.js";
export declare function prefab(source: ArrayBuffer | (() => Promise<ArrayBuffer>), options?: AssetOptions & {
    attribute?: string;
}): number;
export declare const Instance: import("../world.js").DataComponent<{
    prefab: import("../world.js").AssetField;
}>;

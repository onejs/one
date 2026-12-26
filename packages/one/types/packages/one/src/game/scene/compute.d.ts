import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
import { type BufferBinding } from "./buffers.js";
import type { TextureBinding } from "./texture.js";
import type { TgpuFn } from 'typegpu';
export declare const ComputeInput: d.WgslStruct<{
    id: d.Vec3u;
    count: d.Vec3u;
    time: d.F32;
    dt: d.F32;
    params: d.Vec4f;
}>;
type ComputeOptions<S extends d.AnyWgslStruct = d.AnyWgslStruct> = {
    kernel: TgpuFn;
    reads?: {
        sceneDepth?: boolean;
        sceneColor?: boolean;
    };
    workgroup?: readonly [number, number, number];
    buffers?: readonly BufferBinding[];
    textures?: readonly TextureBinding[];
    uniforms?: {
        schema: S;
        value: d.InferInput<NoInfer<S>>;
    };
};
type ComputeAsset = ComputeOptions | {
    source: {
        body: string;
        externals: Record<string, unknown>;
    };
    buffers: readonly BufferBinding[];
};
export declare const computeStore: AssetStore<ComputeAsset>;
export declare function compute<S extends d.AnyWgslStruct>(options: ComputeOptions<S>, asset?: AssetOptions): number;
export declare const firstCompute: () => number | undefined;
export declare const Compute: import("../world.js").DataComponent<{
    compute: import("../world.js").AssetField;
    count: d.Vec3f;
    order: d.I32;
    every: d.U32;
    params: d.Vec4f;
    stage: import("../world.js").EnumField<"frame" | "opaque">;
    camera: import("../world.js").EntityField;
}>;
export {};

import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
import type { BufferBinding } from "./buffers.js";
import type { TextureBinding } from "./texture.js";
import type { TgpuFn } from 'typegpu';
type EffectOptions<S extends d.AnyWgslStruct = d.AnyWgslStruct> = {
    stage: 'opaque' | 'hdr' | 'display';
    reads?: {
        sceneDepth?: boolean;
    };
    uniforms?: {
        schema: S;
        value: d.InferInput<NoInfer<S>>;
    };
    textures?: readonly TextureBinding[];
    buffers?: readonly BufferBinding[];
    fragment: TgpuFn;
};
export declare const effectStore: AssetStore<EffectOptions<d.AnyWgslStruct>>;
export declare function effect<S extends d.AnyWgslStruct>(options: EffectOptions<S>, asset?: AssetOptions): number;
export declare const Effect: import("../world.js").DataComponent<{
    effect: import("../world.js").AssetField;
    camera: import("../world.js").EntityField;
    order: d.I32;
    weight: d.F32;
    params: d.Vec4f;
}>;
export {};

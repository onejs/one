import * as d from 'typegpu/data';
export declare const EffectInput: d.WgslStruct<{
    color: d.Vec4f;
    uv: d.Vec2f;
    texel: d.Vec2f;
    depth: d.F32;
    params: d.Vec4f;
    time: d.F32;
    eye: d.Vec3f;
    ray: d.Vec3f;
}>;
export declare const sampleSceneColor: import("typegpu").TgpuFn<(args_0: d.Vec2f) => d.Vec4f>;
export declare const sampleSceneDepth: import("typegpu").TgpuFn<(args_0: d.Vec2f) => d.F32>;

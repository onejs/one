import * as d from 'typegpu/data';
export declare const LightSample: d.WgslStruct<{
    direction: d.Vec3f;
    color: d.Vec3f;
    shadow: d.F32;
}>;
export declare const lightCount: import("typegpu").TgpuFn<() => d.U32>;
export declare const light: import("typegpu").TgpuFn<(args_0: d.U32, args_1: d.Vec3f) => d.WgslStruct<{
    direction: d.Vec3f;
    color: d.Vec3f;
    shadow: d.F32;
}>>;

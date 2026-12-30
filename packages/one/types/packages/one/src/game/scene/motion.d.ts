import * as d from 'typegpu/data';
export declare const windSway: import("typegpu").TgpuFn<(args_0: d.Vec3f, args_1: d.F32, args_2: d.Vec2f, args_3: d.F32, args_4: d.F32, args_5: d.F32) => d.Vec3f>;
export declare const cloudShadow: import("typegpu").TgpuFn<(args_0: d.Vec3f, args_1: d.Vec3f, args_2: d.Vec2f, args_3: d.F32, args_4: d.F32) => d.F32>;
export declare const waterCaustics: import("typegpu").TgpuFn<(args_0: d.Vec3f, args_1: d.Vec3f, args_2: d.Vec3f, args_3: d.F32, args_4: d.F32) => d.Vec3f>;
export declare const microGrain: import("typegpu").TgpuFn<(args_0: d.Vec3f, args_1: d.Vec3f, args_2: d.F32, args_3: d.F32) => d.Vec4f>;
export declare const blendDetailNormal: import("typegpu").TgpuFn<(args_0: d.Vec3f, args_1: d.Vec3f, args_2: d.F32) => d.Vec3f>;

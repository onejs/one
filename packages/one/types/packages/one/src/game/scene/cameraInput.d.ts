import * as d from 'typegpu/data';
export declare const ViewCamera: d.WgslStruct<{
    viewProjection: d.Mat4x4f;
    inverseViewProjection: d.Mat4x4f;
    eye: d.Vec3f;
    size: d.Vec2f;
}>;
export declare const viewCamera: import("typegpu").TgpuRawCodeSnippet<d.WgslStruct<{
    viewProjection: d.Mat4x4f;
    inverseViewProjection: d.Mat4x4f;
    eye: d.Vec3f;
    size: d.Vec2f;
}>>;
export declare const loadSceneDepth: import("typegpu").TgpuFn<(args_0: d.Vec2u) => d.F32>;
export declare const loadSceneColor: import("typegpu").TgpuFn<(args_0: d.Vec2u) => d.Vec4f>;

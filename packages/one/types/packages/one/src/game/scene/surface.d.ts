import * as d from 'typegpu/data';
export declare const VertexInput: d.WgslStruct<{
    world: d.Vec3f;
    normal: d.Vec3f;
    local: d.Vec3f;
    transform: d.Mat4x4f;
    uv: d.Vec2f;
    custom: d.Vec4f;
    instance: d.Vec4f;
    time: d.F32;
}>;
export declare const VertexOutput: d.WgslStruct<{
    world: d.Vec3f;
    normal: d.Vec3f;
    custom: d.Vec4f;
}>;
export declare const SurfaceInput: d.WgslStruct<{
    color: d.Vec4f;
    world: d.Vec3f;
    local: d.Vec3f;
    normal: d.Vec3f;
    geometricNormal: d.Vec3f;
    view: d.Vec3f;
    uv: d.Vec2f;
    custom: d.Vec4f;
    time: d.F32;
    roughness: d.F32;
    metalness: d.F32;
    screen: d.Vec2f;
    instance: d.Vec4f;
    emissive: d.Vec3f;
    occlusion: d.F32;
}>;
export declare const LightInput: d.WgslStruct<{
    albedo: d.Vec3f;
    normal: d.Vec3f;
    view: d.Vec3f;
    direction: d.Vec3f;
    color: d.Vec3f;
    shadow: d.F32;
    roughness: d.F32;
    metalness: d.F32;
    world: d.Vec3f;
}>;
export declare const Surface: d.WgslStruct<{
    color: d.Vec4f;
    normal: d.Vec3f;
    roughness: d.F32;
    metalness: d.F32;
    emissive: d.Vec3f;
    occlusion: d.F32;
}>;
export declare const attributeStride = 36;
export declare function packVertexAttributes(geometry: {
    vertices: Float32Array;
    uv?: Float32Array;
    custom?: Float32Array;
    uv1?: Float32Array;
    alpha?: Float32Array;
}): Float32Array | null;

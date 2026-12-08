import * as d from 'typegpu/data';
export declare const EffectInput: d.WgslStruct<{
    color: d.Vec4f;
    uv: d.Vec2f;
    depth: d.F32;
    params: d.Vec4f;
    time: d.F32;
    eye: d.Vec3f;
    ray: d.Vec3f;
}>;

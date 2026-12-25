import * as d from 'typegpu/data';
export declare const Skybox: import("../world.js").DataComponent<{
    texture: import("../world.js").AssetField;
    intensity: d.F32;
    rotation: d.F32;
}>;
export declare const Atmosphere: import("../world.js").DataComponent<{
    rayleigh: d.Vec3f;
    mie: d.F32;
    mieAnisotropy: d.F32;
    ozone: d.Vec3f;
    groundAlbedo: d.Vec3f;
    planetRadius: d.F32;
    height: d.F32;
}>;
export declare const ReflectionProbe: import("../world.js").DataComponent<{
    extent: d.Vec3f;
    blend: d.F32;
    intensity: d.F32;
    size: d.U32;
    update: import("../world.js").EnumField<"always" | "moved" | "once">;
    layers: d.U32;
    volumes: d.U32;
}>;
export declare const LightProbes: import("../world.js").DataComponent<{
    counts: d.Vec3f;
    extent: d.Vec3f;
    blend: d.F32;
    intensity: d.F32;
    update: import("../world.js").EnumField<"always" | "moved" | "once">;
    layers: d.U32;
}>;

import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
import { type Bundle } from "../world.js";
import type { Vec2Tuple, Vec3Tuple, Vec4Tuple } from "../math.js";
import type { BufferBinding } from "./buffers.js";
import type { TextureBinding } from "./texture.js";
import type { TgpuFn } from 'typegpu';
export declare const Transform: import("../world.js").DataComponent<{
    position: d.Vec3f;
    rotation: d.Vec4f;
    scale: d.Vec3f;
}>;
export declare const GlobalTransform: import("../world.js").DataComponent<{
    position: d.Vec3f;
    rotation: d.Vec4f;
    scale: d.Vec3f;
}>;
export declare const Model: import("../world.js").DataComponent<{
    mesh: import("../world.js").AssetField;
    material: import("../world.js").AssetField;
    color: d.Vec4f;
    emissive: d.F32;
    custom: d.Vec4f;
}>;
export declare const InstanceBatch: import("../world.js").DataComponent<{
    mesh: import("../world.js").AssetField;
    material: import("../world.js").AssetField;
    count: d.U32;
    countBuffer: import("../world.js").AssetField;
    countOffset: d.U32;
}>;
export declare const ParticleEmitter: import("../world.js").DataComponent<{
    maxCount: d.U32;
}>;
export declare const Layers: import("../world.js").DataComponent<{
    mask: d.U32;
}>;
export declare function layers(...indices: number[]): number;
export declare const Hidden: import("../world.js").DataComponent<{}>;
export declare const InheritedHidden: import("../world.js").DataComponent<{}>;
export declare const Billboard: import("../world.js").DataComponent<{}>;
export declare const NoShadowCast: import("../world.js").DataComponent<{}>;
export declare const NoShadowReceive: import("../world.js").DataComponent<{}>;
export declare const DirectionalLight: import("../world.js").DataComponent<{
    color: d.Vec3f;
    illuminance: d.F32;
    angularSize: d.F32;
    layers: d.U32;
}>;
export declare const PointLight: import("../world.js").DataComponent<{
    color: d.Vec3f;
    intensity: d.F32;
    range: d.F32;
    radius: d.F32;
    layers: d.U32;
}>;
export declare const SpotLight: import("../world.js").DataComponent<{
    color: d.Vec3f;
    intensity: d.F32;
    range: d.F32;
    radius: d.F32;
    inner: d.F32;
    outer: d.F32;
    layers: d.U32;
}>;
export declare const AreaLight: import("../world.js").DataComponent<{
    color: d.Vec3f;
    intensity: d.F32;
    size: d.Vec2f;
    twoSided: import("../world.js").BoolField;
    layers: d.U32;
}>;
export declare const Shadow: import("../world.js").DataComponent<{
    size: d.U32;
    bias: d.F32;
    normalBias: d.F32;
    softness: d.F32;
    filter: import("../world.js").EnumField<"hard" | "pcf" | "pcss">;
    casters: d.U32;
    update: import("../world.js").EnumField<"always" | "moved" | "once">;
    priority: d.F32;
}>;
export declare const Cascades: import("../world.js").DataComponent<{
    count: d.U32;
    distance: d.F32;
    split: d.F32;
    blend: d.F32;
}>;
export declare const ShadowBounds: import("../world.js").DataComponent<{
    center: d.Vec3f;
    radius: d.F32;
}>;
export declare const PerspectiveCamera: import("../world.js").DataComponent<{
    fov: d.F32;
    near: d.F32;
    far: d.F32;
    viewOffset: d.Vec2f;
    clipPlane: d.Vec4f;
}>;
export declare const OrthographicCamera: import("../world.js").DataComponent<{
    height: d.F32;
    near: d.F32;
    far: d.F32;
}>;
export declare const Camera: import("../world.js").DataComponent<{
    order: d.I32;
    target: import("../world.js").AssetField;
    viewport: d.Vec4f;
    renderScale: d.F32;
    layers: d.U32;
    volumes: d.U32;
    clear: import("../world.js").EnumField<"color" | "depth" | "none" | "sky">;
    clearColor: d.Vec4f;
    every: d.U32;
    shadowsFrom: import("../world.js").EntityField;
    material: import("../world.js").AssetField;
}>;
export declare const Volume: import("../world.js").DataComponent<{
    shape: import("../world.js").EnumField<"box" | "global" | "sphere">;
    extent: d.Vec3f;
    blend: d.F32;
    weight: d.F32;
    priority: d.F32;
    layers: d.U32;
}>;
export declare const Sky: import("../world.js").DataComponent<{
    zenith: d.Vec3f;
    horizon: d.Vec3f;
    ground: d.Vec3f;
    clouds: d.F32;
    cloudSpeed: d.Vec2f;
}>;
export declare const Ambient: import("../world.js").DataComponent<{
    color: d.Vec3f;
    intensity: d.F32;
    hemisphere: import("../world.js").BoolField;
}>;
export declare const EnvironmentLight: import("../world.js").DataComponent<{
    diffuse: d.F32;
    specular: d.F32;
    intensity: d.F32;
}>;
export declare const Fog: import("../world.js").DataComponent<{
    color: d.Vec3f;
    near: d.F32;
    far: d.F32;
    density: d.F32;
    height: d.F32;
    falloff: d.F32;
    sunScatter: d.F32;
}>;
export declare const VolumetricFog: import("../world.js").DataComponent<{
    density: d.F32;
    anisotropy: d.F32;
    steps: d.U32;
}>;
export declare const Exposure: import("../world.js").DataComponent<{
    ev100: d.F32;
    compensation: d.F32;
}>;
export declare const Bloom: import("../world.js").DataComponent<{
    intensity: d.F32;
    threshold: d.F32;
    knee: d.F32;
    radius: d.F32;
}>;
export declare const Tonemap: import("../world.js").DataComponent<{
    curve: import("../world.js").EnumField<"aces" | "agx" | "khronos" | "none" | "reinhard">;
}>;
export declare const AmbientOcclusion: import("../world.js").DataComponent<{
    radius: d.F32;
    intensity: d.F32;
}>;
export declare const ColorGrade: import("../world.js").DataComponent<{
    temperature: d.F32;
    tint: d.F32;
    saturation: d.F32;
    contrast: d.F32;
    lift: d.Vec3f;
    gamma: d.Vec3f;
    gain: d.Vec3f;
    lut: import("../world.js").AssetField;
}>;
export declare const Vignette: import("../world.js").DataComponent<{
    intensity: d.F32;
    smoothness: d.F32;
    color: d.Vec3f;
}>;
export declare const FilmGrain: import("../world.js").DataComponent<{
    intensity: d.F32;
    size: d.F32;
}>;
export declare const DepthOfField: import("../world.js").DataComponent<{
    focus: d.F32;
    aperture: d.F32;
}>;
export declare const MotionBlur: import("../world.js").DataComponent<{
    intensity: d.F32;
}>;
export declare const PlanarReflection: import("../world.js").DataComponent<{
    scale: d.F32;
    layers: d.U32;
    clipBias: d.F32;
}>;
export declare const ScreenSpaceReflections: import("../world.js").DataComponent<{
    intensity: d.F32;
    maxDistance: d.F32;
    thickness: d.F32;
    maxRoughness: d.F32;
    steps: d.U32;
}>;
export declare const PickableRaw: import("../world.js").DataComponent<{
    shape: import("../world.js").EnumField<"box" | "cylinder" | "plane">;
    radius: d.F32;
    height: d.F32;
    halfExtents: d.Vec3f;
    size: d.Vec2f;
    offset: d.Vec3f;
}>;
export type PickableInit = {
    shape: 'box';
    halfExtents: Vec3Tuple;
    offset?: Vec3Tuple;
} | {
    shape: 'plane';
    size: Vec2Tuple;
    offset?: Vec3Tuple;
} | {
    shape?: 'cylinder';
    radius?: number;
    height?: number;
    offset?: Vec3Tuple;
};
declare const pickableFn: (init?: PickableInit) => Bundle;
export declare const Pickable: typeof pickableFn & {
    kind: "data";
    id: number;
    fields: {
        shape: import("../world.js").EnumField<"box" | "cylinder" | "plane">;
        radius: d.F32;
        height: d.F32;
        halfExtents: d.Vec3f;
        size: d.Vec2f;
        offset: d.Vec3f;
    };
};
export declare const PointerBackground: import("../world.js").DataComponent<Record<never, import("../world.js").Field>>;
export declare const PointerTarget: import("../world.js").DataComponent<{
    capture: import("../world.js").BoolField;
}>;
export declare const Accessible: import("../world.js").JsComponent<{
    label: string;
}>;
export type Geometry = {
    vertices: Float32Array;
    indices: Uint32Array;
    radius: number;
    uv?: Float32Array;
    custom?: Float32Array;
    skin?: {
        joints: Uint16Array;
        weights: Float32Array;
    };
};
export type MeshGeometry = Geometry & {
    uv1?: Float32Array;
    alpha?: Float32Array;
};
export type SceneReads = {
    sceneDepth?: boolean;
    sceneColor?: boolean;
};
export type AlphaMode = 'opaque' | 'mask' | 'blend' | 'premultiplied' | 'add' | 'multiply';
type MaterialTextures = {
    colorTexture?: number;
    ormTexture?: number;
    normalTexture?: number;
    normalScale?: number;
    detailNormalTexture?: number;
    detailScale?: number;
    detailStrength?: number;
    emissiveTexture?: number;
    textures?: readonly TextureBinding[];
    buffers?: readonly BufferBinding[];
};
export type MaterialOptions = MaterialTextures & {
    shading?: 'lit' | 'unlit';
    color?: Vec4Tuple;
    roughness?: number;
    metalness?: number;
    emissive?: Vec3Tuple;
    alpha?: AlphaMode;
    alphaCutoff?: number;
    transmission?: number;
    ior?: number;
    thickness?: number;
    attenuationColor?: Vec3Tuple;
    attenuationDistance?: number;
    clearcoat?: number;
    clearcoatRoughness?: number;
    specular?: number;
    environmentIntensity?: number;
    tonemapped?: boolean;
    doubleSided?: boolean;
    depthWrite?: boolean;
    sort?: number;
    reads?: SceneReads;
    vertex?: TgpuFn;
    surface?: TgpuFn;
    light?: TgpuFn;
};
type MaterialHooks = {
    volume?: TgpuFn;
    liquid?: TgpuFn;
    ocean?: TgpuFn;
    decal?: {
        angleFade: number;
        edgeFade: number;
    };
};
export type Material = MaterialTextures & MaterialHooks & {
    shading: 'lit' | 'unlit';
    color: [number, number, number, number];
    roughness: number;
    metalness: number;
    emissive: [number, number, number];
    alpha: AlphaMode;
    alphaCutoff: number;
    transmission: number;
    ior: number;
    thickness: number;
    attenuationColor: [number, number, number];
    attenuationDistance: number;
    clearcoat: number;
    clearcoatRoughness: number;
    specular: number;
    environmentIntensity: number;
    tonemapped: boolean;
    doubleSided: boolean;
    depthWrite: boolean;
    sort: number;
    reads?: SceneReads;
    vertex?: TgpuFn;
    surface?: TgpuFn;
    light?: TgpuFn;
    instances?: {
        source: number;
        place: TgpuFn;
        levels?: boolean;
    };
    particles?: {
        source: number;
        placement: string;
        buffer: number;
    };
    cameraMaterial?: {
        source: number;
        format?: GPUTextureFormat;
        code?: (code: string) => string;
    };
    gltf?: {
        occlusion: number;
        strength: number;
        uvSets: readonly number[];
    };
};
export declare const meshStore: AssetStore<MeshGeometry>;
export declare const materialStore: AssetStore<Material>;
export declare function renderMaterial(id: number): {
    id: number;
    sourceId: number;
    value: Material;
    version: number;
} | undefined;
type MeshLod = {
    mesh: number;
    below: number;
};
export declare function mesh(geometry: Geometry | (() => Promise<Geometry>), { lods, ...options }?: AssetOptions & {
    lods?: readonly MeshLod[];
}): number;
export declare function meshLods(id: number): readonly MeshLod[] | undefined;
type Response = Pick<Material, 'ior' | 'thickness' | 'attenuationColor' | 'attenuationDistance' | 'clearcoat' | 'clearcoatRoughness' | 'specular' | 'environmentIntensity'>;
export declare function material(options?: MaterialOptions, asset?: AssetOptions): number;
export declare function registerMaterial(options: MaterialOptions, asset?: AssetOptions, gltf?: Material['gltf'], hooks?: MaterialHooks): number;
export type MaterialUpdate = MaterialTextures & Response & Pick<Material, 'color' | 'roughness' | 'metalness' | 'emissive' | 'alphaCutoff'>;
export declare function setMaterial(id: number, update: Partial<MaterialUpdate>): void;
export declare const standard: number;
export {};

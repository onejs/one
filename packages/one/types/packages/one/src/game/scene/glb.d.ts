import { type Vec3Tuple, type Vec4Tuple } from "../math.js";
import { type Geometry } from "./components.js";
import type { ModelViewerPart } from "./ModelViewer.js";
type Accessor = {
    bufferView?: number;
    byteOffset?: number;
    componentType: number;
    normalized?: boolean;
    count: number;
    type: string;
    sparse?: {
        count: number;
        indices: {
            bufferView: number;
            byteOffset?: number;
            componentType: number;
        };
        values: {
            bufferView: number;
            byteOffset?: number;
        };
    };
};
type Primitive = {
    attributes: Record<string, number>;
    indices?: number;
    material?: number;
    mode?: number;
};
type Node = {
    name?: string;
    extras?: unknown;
    children?: number[];
    mesh?: number;
    skin?: number;
    matrix?: number[];
    translation?: Vec3Tuple;
    rotation?: Vec4Tuple;
    scale?: Vec3Tuple;
};
type TextureInfo = {
    index: number;
    texCoord?: number;
};
type Sampler = {
    wrapS?: number;
    wrapT?: number;
    minFilter?: number;
    magFilter?: number;
};
type GltfMaterial = {
    name?: string;
    doubleSided?: boolean;
    alphaMode?: 'OPAQUE' | 'MASK' | 'BLEND';
    alphaCutoff?: number;
    normalTexture?: TextureInfo & {
        scale?: number;
    };
    occlusionTexture?: TextureInfo & {
        strength?: number;
    };
    emissiveTexture?: TextureInfo;
    emissiveFactor?: [number, number, number];
    pbrMetallicRoughness?: {
        baseColorFactor?: [number, number, number, number];
        baseColorTexture?: TextureInfo;
        metallicRoughnessTexture?: TextureInfo;
        roughnessFactor?: number;
        metallicFactor?: number;
    };
    extensions?: {
        KHR_materials_transmission?: {
            transmissionFactor?: number;
        };
        KHR_materials_ior?: {
            ior?: number;
        };
        KHR_materials_volume?: {
            thicknessFactor?: number;
            attenuationColor?: [number, number, number];
            attenuationDistance?: number;
        };
        KHR_materials_clearcoat?: {
            clearcoatFactor?: number;
            clearcoatRoughnessFactor?: number;
        };
        KHR_materials_specular?: {
            specularFactor?: number;
        };
    };
};
type Gltf = {
    scene?: number;
    scenes?: {
        nodes: number[];
    }[];
    nodes: Node[];
    meshes: {
        primitives: Primitive[];
    }[];
    skins?: {
        joints: number[];
        inverseBindMatrices?: number;
    }[];
    animations?: {
        name?: string;
        channels: {
            sampler: number;
            target: {
                node?: number;
                path: 'translation' | 'rotation' | 'scale' | 'weights';
            };
        }[];
        samplers: {
            input: number;
            output: number;
            interpolation?: 'LINEAR' | 'STEP' | 'CUBICSPLINE';
        }[];
    }[];
    accessors: Accessor[];
    bufferViews: {
        byteOffset?: number;
        byteLength: number;
        byteStride?: number;
    }[];
    materials?: GltfMaterial[];
    textures?: {
        source?: number;
        sampler?: number;
        extensions?: {
            KHR_texture_basisu?: {
                source: number;
            };
        };
    }[];
    images?: {
        bufferView?: number;
        uri?: string;
    }[];
    samplers?: Sampler[];
    extensionsRequired?: string[];
};
export type GlbNode = {
    readonly name: string | null;
    readonly extras: unknown;
};
export type GlbPart = ModelViewerPart & {
    readonly nodes: readonly GlbNode[];
    readonly materialName?: string;
};
export type GlbOptions = {
    nodes: true;
    attribute?: string;
    pool?: number;
};
export declare function local(node: Node): number[];
export declare function nodeTransform(node: Node): {
    position: Vec3Tuple;
    rotation: Vec4Tuple;
    scale: Vec3Tuple;
};
export declare function glb(data: ArrayBuffer): ModelViewerPart[];
export declare function glb(data: ArrayBuffer, options: GlbOptions): GlbPart[];
export declare function open(data: ArrayBuffer, options?: {
    attribute?: string;
    pool?: number;
}): {
    gltf: Gltf;
    part: (primitive: Primitive, m: number[], nodes: readonly GlbNode[], skin?: Geometry['skin']) => {
        mesh: number;
        position: [number, number, number];
        material: number;
        nodes: readonly GlbNode[];
        materialName: string | undefined;
    };
    roots: number[];
    read: (index: number) => {
        values: Float32Array<ArrayBuffer>;
        width: number;
        componentType: number;
        normalized: boolean;
    };
    held: number[];
};
export {};

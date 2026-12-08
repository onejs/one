import { type TgpuSlot } from 'typegpu';
import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
type TextureKind = '2d' | 'cube' | '3d';
type TextureFormats = {
    '2d': ReturnType<typeof d.texture2d>;
    cube: ReturnType<typeof d.textureCube>;
    '3d': ReturnType<typeof d.texture3d>;
};
export type TextureSlot<K extends TextureKind = TextureKind> = {
    readonly kind: K;
    readonly texture: TgpuSlot<d.InferGPU<TextureFormats[K]>>;
    readonly sampler: TgpuSlot<d.InferGPU<d.WgslSampler>>;
};
export type TextureBinding = {
    readonly slot: {
        [K in TextureKind]: TextureSlot<K>;
    }[TextureKind];
    readonly texture: number;
};
export type TextureSource = string | Uint8Array<ArrayBuffer> | ImageBitmap | {
    width: number;
    height: number;
    depth?: number;
    data: Uint8Array<ArrayBuffer>;
};
export type TextureOptions = {
    kind?: TextureKind;
    colorSpace?: 'linear' | 'srgb';
    mipmaps?: boolean;
    sampler?: Pick<GPUSamplerDescriptor, 'addressModeU' | 'addressModeV' | 'addressModeW' | 'magFilter' | 'minFilter' | 'mipmapFilter'>;
};
export declare function textureSlot(kind?: '2d'): TextureSlot<'2d'>;
export declare function textureSlot<K extends TextureKind>(kind: K): TextureSlot<K>;
export declare function textureSlot(kind?: TextureKind): TextureBinding['slot'];
type TextureAsset = {
    source: Exclude<TextureSource, string | Uint8Array>;
    options: TextureOptions;
};
export declare const textureStore: AssetStore<TextureAsset>;
export declare function texture(source: TextureSource | (() => Promise<TextureSource>), options?: TextureOptions & AssetOptions): number;
export {};

import { type TgpuSlot } from 'typegpu';
import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
import type { BlockImage } from "./ktx2.js";
type TextureKind = '2d' | 'cube' | '3d';
type TextureFormats = {
    '2d': ReturnType<typeof d.texture2d>;
    cube: ReturnType<typeof d.textureCube>;
    '3d': ReturnType<typeof d.texture3d>;
};
export type TextureFormat = 'rgba8unorm' | 'rgba16float' | 'r32float' | 'rgba32float' | 'r32uint';
export declare const texelBytes: {
    rgba8unorm: number;
    rgba16float: number;
    r32float: number;
    rgba32float: number;
    r32uint: number;
};
export declare const filterable: (format?: TextureFormat) => format is "rgba16float" | "rgba8unorm" | undefined;
export type TextureSlot<K extends TextureKind = TextureKind> = {
    readonly kind: K;
    readonly access: 'read' | 'write';
    readonly format?: TextureFormat;
    readonly texture: TgpuSlot<d.InferGPU<TextureFormats[K]>>;
    readonly sampler: TgpuSlot<d.InferGPU<d.WgslSampler>>;
};
type SlotOptions = {
    access?: 'read' | 'write';
    format?: TextureFormat;
};
export type TextureBinding = {
    readonly slot: {
        [K in TextureKind]: TextureSlot<K>;
    }[TextureKind];
    readonly texture: number;
};
export type TextureExternalImage = ImageBitmap | HTMLCanvasElement | OffscreenCanvas | HTMLVideoElement;
export type TextureSource = string | Uint8Array<ArrayBuffer> | TextureExternalImage | {
    width: number;
    height: number;
    depth?: number;
    data?: ArrayBufferView<ArrayBuffer>;
};
export type TextureWriteSource = TextureExternalImage | {
    width: number;
    height: number;
    data: ArrayBufferView<ArrayBuffer>;
};
export type TextureOptions = {
    kind?: TextureKind;
    colorSpace?: 'linear' | 'srgb';
    mipmaps?: boolean;
    format?: TextureFormat;
    sampler?: Pick<GPUSamplerDescriptor, 'addressModeU' | 'addressModeV' | 'addressModeW' | 'magFilter' | 'minFilter' | 'mipmapFilter'>;
};
export declare function textureSlot(kind?: '2d', options?: SlotOptions): TextureSlot<'2d'>;
export declare function textureSlot<K extends TextureKind>(kind: K, options?: SlotOptions): TextureSlot<K>;
export declare function textureSlot(kind?: TextureKind, options?: SlotOptions): TextureBinding['slot'];
type TextureAsset = {
    source: Exclude<TextureSource, string | Uint8Array> | BlockImage;
    options: TextureOptions;
};
export declare function isImageBitmap(value: unknown): value is ImageBitmap;
export declare function isExternalImage(value: unknown): value is TextureExternalImage;
export declare function textureDimensions(source: Exclude<TextureSource, string | Uint8Array> | BlockImage): {
    width: number;
    height: number;
};
export declare const textureGpu: {
    flush: Set<(id: number, source: TextureWriteSource) => void>;
};
export declare const textureStore: AssetStore<TextureAsset>;
export declare function texture(source: TextureSource | (() => Promise<TextureSource>), options?: TextureOptions & AssetOptions): number;
export declare function writeTexture(id: number, source: TextureWriteSource): void;
export {};

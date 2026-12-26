import { type TgpuSlot } from 'typegpu';
import * as d from 'typegpu/data';
import { AssetStore, type AssetOptions } from "../assets.js";
type BufferAsset = {
    schema: d.AnyWgslData;
    count: number;
    bytes: number;
    writes: {
        offset: number;
        data: Uint8Array<ArrayBuffer>;
    }[];
    reads: {
        offset: number;
        size: number;
        resolve: (data: ArrayBuffer) => void;
        reject: (error: unknown) => void;
    }[];
};
export type BufferSlot<S extends d.AnyWgslData = d.AnyWgslData> = {
    readonly schema: S;
    readonly access: 'read' | 'write';
    readonly data: TgpuSlot<d.Infer<S>[]>;
};
export type BufferBinding = {
    readonly slot: BufferSlot;
    readonly buffer: number;
};
export declare const bufferStore: AssetStore<BufferAsset>;
export declare const countBuffers: Set<number>;
export declare const bufferGpu: {
    flush?: (id: number) => void;
};
export declare function buffer(schema: d.AnyWgslData, options: {
    count: number;
    data?: ArrayBufferView;
} & AssetOptions): number;
export declare function writeBuffer(id: number, data: ArrayBufferView, offset?: number): void;
export declare function readBuffer(id: number, offset?: number, count?: number): Promise<ArrayBuffer>;
export declare function bufferSlot<S extends d.AnyWgslData>(schema: S, access?: 'read' | 'write'): BufferSlot<S>;
export {};

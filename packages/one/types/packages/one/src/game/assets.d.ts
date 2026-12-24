import { type Message, type World } from "./world.js";
export type AssetKind = 'mesh' | 'material' | 'texture' | 'renderTarget' | 'effect' | 'buffer' | 'compute' | 'prefab' | 'clip' | 'skeleton' | 'audio' | 'custom';
type AssetState = 'loading' | 'ready' | 'evicted' | 'failed' | 'released';
export type AssetOptions = {
    pool?: number;
    fallback?: number;
    label?: string;
};
export type PoolBudget = {
    cpu?: number;
    gpu?: number;
    label?: string;
};
export type AssetInfo = {
    readonly state: AssetState;
    readonly cpu: number;
    readonly gpu: number;
    readonly uses: number;
    readonly holds: number;
};
type AssetEventPayload = {
    readonly id: number;
    readonly state: 'ready' | 'evicted' | 'failed';
    readonly error?: string;
};
type PoolStats = {
    readonly id: number;
    readonly label: string;
    readonly cpu: number;
    readonly gpu: number;
    readonly cpuBudget: number;
    readonly gpuBudget: number;
    readonly overBudget: boolean;
};
export type AssetMemoryStats = {
    readonly cpu: number;
    readonly gpu: number;
    readonly overBudget: boolean;
    readonly pools: readonly PoolStats[];
};
type AssetRecord = {
    slot: number;
    generation: number;
    id: number;
    kind: AssetKind;
    pool: number;
    fallback: number;
    label: string;
    state: AssetState;
    holds: number;
    uses: number;
    cpu: number;
    gpu: number;
    lastUsedFrame: number;
    loader?: () => Promise<unknown>;
    measureCpu: (data: unknown) => number;
    setData: (data: unknown) => void;
    clearData: () => void;
    retainCpu: boolean;
    error?: string;
    version: number;
    forEachDependency?: (visit: (id: number) => void) => void;
};
export declare function scheduleNotify(): void;
export declare function attachWorldAssets(world: World): () => undefined;
export declare function watchAssets(listener: () => void): () => undefined;
export declare function onAssetEvict(listener: (record: AssetRecord) => void): () => undefined;
export declare function pool(budget?: PoolBudget): number;
export declare class AssetStore<T> {
    readonly kind: AssetKind;
    private measure;
    private retainCpuDefault;
    private values;
    constructor(kind: AssetKind, measure: (data: T) => number, retainCpuDefault?: boolean);
    register(dataOrLoader: T | (() => Promise<T>), options?: AssetOptions & {
        retainCpu?: boolean;
        forEachDependency?: AssetRecord['forEachDependency'];
        onDrop?: (value: T) => void;
    }): number;
    resolve(id: number): {
        id: number;
        record: AssetRecord;
        value: T;
    } | undefined;
    get(id: number): T | undefined;
    set(id: number, value: T): void;
    entries(): Array<{
        id: number;
        record: AssetRecord;
        value: T | undefined;
    }>;
}
export declare function hold(id: number): void;
export declare function release(id: number): void;
export declare function info(id: number): AssetInfo;
export declare function custom<T>(dataOrLoader: T | (() => Promise<T>), options?: AssetOptions): number;
export declare function read(id: number): unknown;
export declare function recordOf(id: number): AssetRecord | undefined;
export declare function markUploaded(id: number, gpuBytes: number, dropCpu?: boolean): void;
export declare function touchAsset(id: number): void;
export declare function worldAssetStatus(world: World): {
    loading: boolean;
    failed?: string;
};
export declare function syncAssetLifetimes(): AssetMemoryStats;
export declare const Assets: Readonly<{
    pool: typeof pool;
    hold: typeof hold;
    release: typeof release;
    info: typeof info;
    custom: typeof custom;
    read: typeof read;
    Event: Message<AssetEventPayload>;
}>;
export {};

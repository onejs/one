import type { AssetMemoryStats } from "../assets.js";
export type Quality = {
    dpr?: number | readonly [number, number];
    renderScale?: number;
    pixelBudget?: number;
    dynamicScale?: {
        min: number;
        max?: number;
        frameMs: number;
    };
    msaa?: 1 | 4;
    antialias?: 'none' | 'taa';
    shadowAtlas?: 1024 | 2048 | 4096 | 8192;
    shadowScale?: number;
    maxCascades?: 1 | 2 | 3 | 4;
    lightsPerCluster?: number;
    effects?: 'low' | 'medium' | 'high';
    frameRate?: 'display' | 30 | 60 | 120;
};
export type ResolvedQuality = {
    readonly dprMin: number;
    readonly dprMax: number;
    readonly renderScale: number | undefined;
    readonly pixelBudget: number;
    readonly dynamicScale: Quality['dynamicScale'];
    readonly msaa: 1 | 4;
    readonly antialias: 'none' | 'taa';
    readonly shadowAtlas: 1024 | 2048 | 4096 | 8192;
    readonly shadowScale: number;
    readonly maxCascades: 1 | 2 | 3 | 4;
    readonly lightsPerCluster: number;
    readonly effects: 'low' | 'medium' | 'high';
    readonly frameRate: 'display' | 30 | 60 | 120;
};
declare function forDevice(): Quality;
export declare function resolveQuality(input?: Quality): ResolvedQuality;
export declare function computeBackingSize(cssWidth: number, cssHeight: number, devicePixelRatio: number, q: ResolvedQuality, dynamic?: number): {
    width: number;
    height: number;
    scene: [width: number, height: number];
    dpr: number;
    renderScale: number;
};
export declare function frameSchedule(readRate: () => ResolvedQuality['frameRate']): () => (time: number) => boolean;
export declare function dynamicScaler({ min, max, frameMs, }: NonNullable<Quality['dynamicScale']>): {
    readonly scale: number;
    frame(interval: number, work: number): boolean;
};
export declare const quality: Readonly<{
    low: Readonly<Quality>;
    medium: Readonly<Quality>;
    high: Readonly<Quality>;
    ultra: Readonly<Quality>;
    forDevice: typeof forDevice;
}>;
export type ShadowAtlasStats = {
    readonly size: number;
    readonly tilesUsed: number;
    readonly lightsDropped: number;
    readonly cachedSkips: number;
};
export type FrameStats = {
    draws: number;
    instances: number;
    interval: number;
    sim: number;
    render: number;
    timestamp: number;
    renderScale: number;
    dpr: number;
    backingSize: [number, number];
    shadowAtlas: ShadowAtlasStats;
    assets: AssetMemoryStats;
};
export {};

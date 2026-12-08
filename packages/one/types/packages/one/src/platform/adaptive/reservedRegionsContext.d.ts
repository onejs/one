import type { ReservedRegion, ReservedRegionOptions, WindowSegment } from "./types.js";
export interface ReservedRegionsSnapshot {
    regions: readonly ReservedRegion[];
    ready: boolean;
    bounds: {
        width: number;
        height: number;
    } | null;
}
export declare const ReservedRegionsContext: import("react").Context<ReservedRegionsSnapshot | null>;
export declare function useRegions(options?: ReservedRegionOptions): readonly ReservedRegion[];
export declare function useReady(): boolean;
export declare function useSegments(): readonly WindowSegment[];
export declare function useSpanning(): boolean;

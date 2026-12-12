import { type InitialRouteData, type LoaderMatch } from "../../../one-route-manifest/src/loaders.js";
import type { Entry, Location } from "./navigation.js";
import type { RouteModuleCache } from "./routeModules.js";
export type LoaderTransport = (location: Location, refetch?: number, prefetch?: boolean) => Promise<unknown>;
export declare class LoaderResponseError extends Error {
    readonly routeId: string;
    constructor(message: string, routeId: string);
}
export interface LoaderTimingEntry {
    path: string;
    startTime: number;
    moduleLoadTime?: number;
    executionTime?: number;
    totalTime?: number;
    error?: string;
    source: 'prefetch' | 'preload' | 'initial' | 'refetch';
}
export declare function getLoaderTimingHistory(): LoaderTimingEntry[];
interface LoaderState {
    matches: readonly LoaderMatch[];
    state: 'idle' | 'loading';
    error?: Error;
    redirected?: true;
}
export declare class LoaderStore {
    #private;
    constructor(modules: RouteModuleCache, transport?: LoaderTransport);
    retainHistory(entries: readonly Entry[]): void;
    retain(location: Location): () => void;
    isPrepared(location: Location): boolean;
    seed(location: Location, initial: InitialRouteData): void;
    snapshot(location: Location): LoaderState;
    sameRequest(left: Location, right: Location): boolean;
    subscribe: (listener: () => void) => () => void;
    hasNoLoaderSync(location: Location): boolean;
    prepare(location: Location, refetch?: boolean, source?: LoaderTimingEntry['source']): Promise<string | undefined>;
}
export {};

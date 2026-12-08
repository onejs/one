import { type RouteManifest } from "../../../one-route-manifest/src/manifest.js";
import type { NavigationSession } from "./navigationSession.js";
import type { AppRuntime } from "./routeContext.js";
import type { WarmNavigationSnapshot, WarmStartOptions, WebAppFlags } from "../../../one-bundler/src/projectOptions.js";
export interface WarmStateStorage {
    getItem(key: string): string | null;
    setItem(key: string, value: string): void;
    removeItem(key: string): void;
}
export interface WarmStateEnvelope {
    v: 1;
    schemaVersion: number;
    updatedAt: number;
    pathname?: string;
    state?: WarmNavigationSnapshot;
    sources: Record<string, unknown>;
}
export interface WarmStateSource<T = unknown> {
    getSnapshot(): T;
    hydrate(value: T): void;
    validate?(value: unknown): value is T;
}
type WarmConfig = WarmStartOptions & {
    storage?: WarmStateStorage;
    now?: () => number;
};
type WarmRouteImports = Record<string, () => Promise<unknown>>;
type WarmInitialOptions = {
    routes?: WarmRouteImports;
    flags?: WebAppFlags;
    manifest?: RouteManifest;
};
export declare function createWarmState(fallbackStorage?: WarmStateStorage, native?: boolean): {
    bindNativeStorage: (storage: WarmStateStorage | undefined) => void;
    clear: ({ keepConfig }?: {
        keepConfig?: boolean;
    }) => void;
    configure: (options: WarmConfig) => void;
    enabled: () => boolean;
    flush: () => boolean;
    getHydrated: () => WarmStateEnvelope | null;
    hydrate: ({ routes, flags, manifest }?: WarmInitialOptions) => WarmStateEnvelope | null;
    hasPreload: () => boolean;
    isErrored: () => boolean;
    markError: () => void;
    read: () => {
        path: string;
        history: string[];
    } | undefined;
    readWeb: () => {
        path: string;
        history: string[];
    } | undefined;
    recover: () => void;
    register: <T>(key: string, source: WarmStateSource<T>) => () => void;
    schedule: (navState?: unknown, pathname?: string) => void;
    settle: () => void;
    waitForPreload: (timeoutMs?: number) => Promise<void>;
};
type WarmState = ReturnType<typeof createWarmState>;
export declare function getWarmState(): {
    bindNativeStorage: (storage: WarmStateStorage | undefined) => void;
    clear: ({ keepConfig }?: {
        keepConfig?: boolean;
    }) => void;
    configure: (options: WarmConfig) => void;
    enabled: () => boolean;
    flush: () => boolean;
    getHydrated: () => WarmStateEnvelope | null;
    hydrate: ({ routes, flags, manifest }?: WarmInitialOptions) => WarmStateEnvelope | null;
    hasPreload: () => boolean;
    isErrored: () => boolean;
    markError: () => void;
    read: () => {
        path: string;
        history: string[];
    } | undefined;
    readWeb: () => {
        path: string;
        history: string[];
    } | undefined;
    recover: () => void;
    register: <T>(key: string, source: WarmStateSource<T>) => () => void;
    schedule: (navState?: unknown, pathname?: string) => void;
    settle: () => void;
    waitForPreload: (timeoutMs?: number) => Promise<void>;
} & {
    prepareRestoredRoute: typeof prepareRestoredRoute;
    connectWeb(navigation: NavigationSession): (() => void) | undefined;
};
export declare const clearWarmState: WarmState['clear'];
export declare const configureWarmState: WarmState['configure'];
export declare const flushWarmState: WarmState['flush'];
export declare const getHydratedWarmState: WarmState['getHydrated'];
export declare const hydrateWarmInitialLoad: WarmState['hydrate'];
export declare const isWarmRoutePreloadPending: WarmState['hasPreload'];
export declare const registerWarmStateSource: WarmState['register'];
export declare const scheduleWarmStatePersist: WarmState['schedule'];
export declare const waitForWarmRoutePreload: WarmState['waitForPreload'];
export declare function prepareRestoredRoute(runtime: AppRuntime, saved: string): Promise<string>;
export {};

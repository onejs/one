import { type CompilerPlugin } from "../../one-bundler/src/types.js";
import type { NativeBundle, NativePlatform, NativeAotModule, NativeUpdate, Revision } from "./types.js";
import type { BunPlugin } from "../../one-bundler/src/userBunPlugins.js";
export interface NativeEngineOptions {
    root: string;
    entry: string;
    platform: NativePlatform;
    cacheDir: string;
    dependencyRoot?: string;
    bun?: string;
    serverUrl?: string;
    hotPath?: string;
    deferredRouteUrl?: string;
    reactDevtools?: string;
    define?: Record<string, string>;
    alias?: Record<string, string>;
    conditions?: readonly string[];
    projectPackages?: readonly string[];
    plugins?: readonly CompilerPlugin[];
    bunPlugins?: readonly BunPlugin[];
    assetUrl?: (file: string) => string;
    onUpdate?: (update: NativeUpdate) => void;
    rebuildNativeHost?: () => Promise<void>;
}
export type WebEngineOptions = Omit<NativeEngineOptions, 'platform'> & {
    platform: 'web';
    refreshRouteRoot: string;
    watch?: boolean;
};
export declare function createNativeDevEngine(options: NativeEngineOptions): Promise<{
    update: (changed: string[]) => Promise<NativeBundle>;
    waitForUpdates(): Promise<void>;
    prepareRoutes(ids: readonly string[]): Promise<void>;
    prepareAllRoutes(): Promise<void>;
    routeBundle(id: string, requestedEpoch: string | null, requestedSequence: string | null, installed: string | null): Promise<NativeBundle | {
        stale: Revision;
    } | undefined>;
    getAotGraph: () => Promise<{
        entry: string;
        define: Record<string, string>;
        modules: NativeAotModule[];
    }>;
    getSourceMap: (sourceUrl: string) => string | undefined;
    revision: () => Promise<{
        epoch: `${string}-${string}-${string}-${string}-${string}`;
        sequence: number;
    }>;
    moduleIds: () => Promise<string[]>;
    getBundle(): Promise<NativeBundle>;
    getModuleSource: (embeddedModule: (id: string) => string | undefined) => Promise<{
        code: string;
        map: string;
        revision: Revision;
        workerEntries?: ReadonlyMap<string, string>;
        imports: {
            [k: string]: "cjs" | "esm";
        };
    }>;
    close(): Promise<void>;
}>;
export declare function createWebDevEngine(options: WebEngineOptions): Promise<{
    update: (changed: string[]) => Promise<NativeBundle>;
    waitForUpdates(): Promise<void>;
    prepareRoutes(ids: readonly string[]): Promise<void>;
    prepareAllRoutes(): Promise<void>;
    routeBundle(id: string, requestedEpoch: string | null, requestedSequence: string | null, installed: string | null): Promise<NativeBundle | {
        stale: Revision;
    } | undefined>;
    getAotGraph: () => Promise<{
        entry: string;
        define: Record<string, string>;
        modules: NativeAotModule[];
    }>;
    getSourceMap: (sourceUrl: string) => string | undefined;
    revision: () => Promise<{
        epoch: `${string}-${string}-${string}-${string}-${string}`;
        sequence: number;
    }>;
    moduleIds: () => Promise<string[]>;
    getBundle(): Promise<NativeBundle>;
    getModuleSource: (embeddedModule: (id: string) => string | undefined) => Promise<{
        code: string;
        map: string;
        revision: Revision;
        workerEntries?: ReadonlyMap<string, string>;
        imports: {
            [k: string]: "cjs" | "esm";
        };
    }>;
    close(): Promise<void>;
}>;
export declare function buildNativeBundle(options: Omit<NativeEngineOptions, 'serverUrl' | 'onUpdate'>): Promise<{
    code: string;
    map: string;
    revision: Revision;
    workerEntries?: ReadonlyMap<string, string>;
    mode: "production";
    aot: {
        entry: string;
        define: Record<string, string>;
        modules: NativeAotModule[];
    };
}>;
export declare function buildNativeModuleSource(options: Omit<NativeEngineOptions, 'serverUrl' | 'onUpdate'>, embeddedModule: (id: string) => string | undefined): Promise<{
    code: string;
    map: string;
    revision: Revision;
    workerEntries?: ReadonlyMap<string, string>;
    imports: {
        [k: string]: "cjs" | "esm";
    };
}>;

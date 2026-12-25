import type { SourceEdits } from "./sourceEdits.js";
import type { SourceSyntax } from "./sourceSyntax.js";
import type { WebBootstrapPreloads } from "./webServerContract.js";
export declare const virtualNamespace = "one-virtual";
export interface BuildEnvironment {
    name: string;
    consumer: 'client' | 'server';
    mode: 'development' | 'production';
    platform: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows';
}
export type ModuleLoader = 'js' | 'jsx' | 'ts' | 'tsx' | 'json' | 'css' | 'file' | 'wasm';
export type ImportKind = 'import' | 'require' | 'dynamic-import' | 'other' | 'unknown';
export type ModuleKind = 'file' | 'virtual';
export interface WebClientAssets {
    entry: string;
    bootstrapPreloads?: WebBootstrapPreloads;
    staticPreloads?: ReadonlyMap<string, readonly string[]>;
    entryPreloads?: readonly string[];
    routePreloads?: Record<string, string[]>;
    routeCss?: Record<string, string[]>;
    routeDocumentCss?: Record<string, string>;
    css?: readonly string[];
    cssContentsByPath?: Record<string, string>;
    styleNames?: ReadonlyMap<string, string>;
}
export type ResolvedModule = {
    kind: 'file';
    path: string;
    external?: boolean;
} | {
    kind: 'virtual';
    id: string;
};
export interface LoadedModule {
    contents: string | Uint8Array;
    loader: ModuleLoader;
    map?: string;
    watchFiles?: readonly string[];
    watchDirectories?: readonly string[];
}
export interface CompilerPlugin {
    name: string;
    namespaces?: readonly string[];
    resolve?: (specifier: string, importer: string, environment: BuildEnvironment, kind: ImportKind) => ResolvedModule | undefined;
    load?: {
        filter: RegExp;
        otherFiles?: true;
        run: (id: string, environment: BuildEnvironment, kind: ModuleKind) => LoadedModule | undefined | Promise<LoadedModule | undefined>;
    };
    syntax?: {
        filter: RegExp;
        run(source: string, file: string, environment: BuildEnvironment, kind: ModuleKind, syntax: () => SourceSyntax, edits: () => SourceEdits): void;
    };
    transform?: {
        filter: RegExp;
        run: (module: LoadedModule, id: string, environment: BuildEnvironment, kind: ModuleKind) => LoadedModule | undefined | Promise<LoadedModule | undefined>;
    };
}

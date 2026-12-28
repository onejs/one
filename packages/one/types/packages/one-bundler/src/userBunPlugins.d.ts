import type { BuildEnvironment, CompilerPlugin } from "./types.js";
type PluginTarget = 'bun' | 'node' | 'browser';
type PluginFilter = {
    filter: RegExp;
    namespace?: string;
};
type PluginLoader = 'js' | 'jsx' | 'ts' | 'tsx' | 'json' | 'jsonc' | 'toml' | 'yaml' | 'xml' | 'file' | 'napi' | 'wasm' | 'text' | 'css' | 'html';
type PluginImportKind = 'import-statement' | 'require-call' | 'require-resolve' | 'dynamic-import' | 'import-rule' | 'url-token' | 'internal' | 'entry-point-run' | 'entry-point-build';
type PluginResolveResult = {
    path: string;
    namespace?: string;
    external?: boolean;
};
type PluginLoadResult = {
    contents: string | ArrayBufferView | ArrayBuffer | SharedArrayBuffer;
    loader?: PluginLoader;
} | {
    exports: Record<string, unknown>;
    loader: 'object';
};
interface PluginBuilder {
    config: {
        root?: string;
        target?: PluginTarget;
        define?: Record<string, string>;
        entrypoints: string[];
        plugins: BunPlugin[];
    };
    onResolve(filter: PluginFilter, callback: (args: {
        path: string;
        importer: string;
        namespace: string;
        resolveDir: string;
        kind: PluginImportKind;
    }) => PluginResolveResult | null | undefined | Promise<PluginResolveResult | null | undefined>): this;
    onLoad(filter: PluginFilter, callback: (args: {
        path: string;
        namespace: string;
        loader: PluginLoader;
        defer(): Promise<void>;
    }) => PluginLoadResult | void | Promise<PluginLoadResult | void>): this;
}
export interface BunPlugin {
    name: string;
    target?: PluginTarget;
    setup(builder: PluginBuilder): void | Promise<void>;
}
interface UserCompilerPlugin extends CompilerPlugin {
    matchesResolve?: (specifier: string) => boolean;
}
export declare function userBunPlugins(plugins: readonly BunPlugin[] | undefined, root: string, target: PluginTarget, mode: BuildEnvironment['mode']): Promise<UserCompilerPlugin[]>;
export {};

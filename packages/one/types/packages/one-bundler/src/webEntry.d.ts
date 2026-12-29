import type { OneProjectOptions, WebAppFlags } from "./projectOptions.js";
import type { CompilerPlugin } from "./types.js";
import type { ProjectRoutes } from "../../one-route-manifest/src/project.js";
export declare function resolveWebRenderer(root: string, renderer?: string): string;
export declare const clientRoutesGlobal = "globalThis.__ONE_BUN_ROUTES__";
export declare function createWebEntry(options: {
    root: string;
    projectRoutes: ProjectRoutes;
    oneOptions: OneProjectOptions;
    development: boolean;
    cacheKey: string;
    flags?: WebAppFlags;
    renderer?: string;
    headlessRuntime?: string;
    registerWorker: (path: string, contents: string) => string;
}): Promise<{
    id: string;
    plugin: CompilerPlugin;
    renderer: string;
    setupModule: string | undefined;
    pageEntries: string[] | undefined;
    manifest: () => import("../../one-route-manifest/src/manifest.js").RouteManifest;
    signature(): string;
}>;

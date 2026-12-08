import type { RenderMode, RoutePlatform } from "./routePlatform.js";
export interface ManifestOptions {
    platform?: RoutePlatform;
    defaultMode?: RenderMode;
    native?: boolean;
}
export interface RouteEntry {
    kind: 'page' | 'api' | 'layout' | 'middleware' | 'document' | 'sitemap';
    parts: string[];
    file: string;
    scope: string;
    parents: readonly string[];
    mode?: RenderMode;
}
export declare function fileStem(file: string): string | undefined;
export declare function fileRenderMode(part: string): "api" | "spa" | "ssg" | "ssr" | undefined;
export declare function selectRouteFiles(files: readonly string[], { platform, native }: ManifestOptions): Map<string, {
    file: string;
    priority: number;
}>;
export declare function fileRouteEntries(files: readonly string[], options: ManifestOptions, { flat, prefix, scope, parents, }?: {
    flat?: boolean;
    prefix?: readonly string[];
    scope?: string;
    parents?: readonly string[];
}): RouteEntry[];

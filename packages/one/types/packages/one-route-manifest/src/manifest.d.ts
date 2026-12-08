import { type ManifestOptions, type RouteEntry } from "./routeEntries.js";
import type { RenderMode } from "./routePlatform.js";
export { platformSuffixes, type RenderMode, type RoutePlatform } from "./routePlatform.js";
export type RouteSegment = {
    kind: 'static';
    value: string;
} | {
    kind: 'group';
    value: string;
} | {
    kind: 'param' | 'catchAll';
    name: string;
    optional: boolean;
} | {
    kind: 'notFound';
};
export interface RouteModule {
    file: string;
    pattern: string;
    segments: readonly RouteSegment[];
    mode?: RenderMode;
}
export interface PageRoute extends RouteModule {
    mode: RenderMode;
    layouts: readonly RouteModule[];
    middlewares: readonly string[];
    slot?: string;
    intercept?: {
        levels: number | 'root';
        pattern: string;
    };
}
export interface ApiRoute extends RouteModule {
    middlewares: readonly string[];
}
export interface RouteManifest {
    pages: PageRoute[];
    api: ApiRoute[];
    layouts: RouteModule[];
    middleware: string[];
    document?: string;
    sitemap?: string;
}
export declare function parseRoutePattern(pattern: string): RouteSegment[];
export declare function createRouteManifest(files: readonly string[], options?: ManifestOptions): RouteManifest;
export declare function compileRouteManifest(entries: readonly RouteEntry[], defaultMode?: RenderMode): RouteManifest;
export declare function publicPath(segments: readonly RouteSegment[]): string;
export declare function projectRouteKey(routerRoot: string, file: string): string;

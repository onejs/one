import { type ManifestOptions } from "./routeEntries.js";
type RouteSource = {
    kind: 'config';
    directory: string;
    file: string;
} | {
    kind: 'directory' | 'flat';
    directory: string;
};
export declare function discoverRouteSource(root: string, explicitDirectory?: string): RouteSource;
export type ProjectRoutes = Awaited<ReturnType<typeof discoverProjectRoutes>>;
export declare function discoverProjectRoutes(root: string, helpers: string, explicitDirectory?: string): Promise<{
    kind: 'config';
    directory: string;
    file: string;
    routerRoot: string;
    reload(changed: string | undefined): Promise<boolean>;
    watches(file: string): boolean;
    scan(options?: ManifestOptions & {
        ignored?: readonly string[];
    }): {
        manifest: import("./manifest.js").RouteManifest;
        paths: string[];
        rootMiddleware: string[];
        commands: string | undefined;
        desktop: string | undefined;
    };
} | {
    kind: 'directory' | 'flat';
    directory: string;
    routerRoot: string;
    reload(changed: string | undefined): Promise<boolean>;
    watches(file: string): boolean;
    scan(options?: ManifestOptions & {
        ignored?: readonly string[];
    }): {
        manifest: import("./manifest.js").RouteManifest;
        paths: string[];
        rootMiddleware: string[];
        commands: string | undefined;
        desktop: string | undefined;
    };
}>;
export {};

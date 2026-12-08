import type { RenderMode, RouteManifest, RouteModule } from "../../one-route-manifest/src/manifest.js";
import type { LoaderMatch, LoaderProps as SharedLoaderProps } from "../../one-route-manifest/src/loaders.js";
import type { RouteParams } from "../../one-route-manifest/src/match.js";
export type LoaderProps = SharedLoaderProps<RouteParams, Record<string, unknown>>;
export interface WebBootstrapPreloads {
    common: string[];
    document?: string[];
    spa?: string[];
}
interface WebRenderProps {
    path: string;
    mode: RenderMode | 'spa-shell';
    notFound?: boolean;
    loaderProps: LoaderProps;
    loaderData: unknown;
    matches: LoaderMatch[];
    bootstrapPreloads?: WebBootstrapPreloads;
    preloads?: string[];
    css?: string[];
    cssContents?: string[];
}
export interface WebServerBuild {
    constants: {
        CACHE_KEY: string;
    };
    manifest: RouteManifest;
    rootMiddleware?: readonly string[];
    loaders: Record<string, boolean>;
    routeMap: Record<string, string>;
    bootstrapPreloads?: WebBootstrapPreloads;
    routeToBuildInfo: Record<string, {
        cleanPath: string;
        preloads: string[];
        css: string[];
    }>;
    preloads: Record<string, boolean>;
    cssPreloads: Record<string, boolean>;
    cssContentsByPath?: Record<string, string>;
    redirects?: {
        source: string;
        destination: string;
        permanent?: boolean;
    }[];
}
export type WorkerContext = {
    env?: Record<string, unknown>;
    executionCtx?: {
        waitUntil(promise: Promise<unknown>): void;
        passThroughOnException(): void;
    };
};
export type Endpoint<Params = RouteParams, Result = unknown> = (request: Request, options: {
    params: Params;
    worker?: WorkerContext;
}) => Result;
export type Middleware = (options: {
    request: Request;
    context: Record<string, unknown>;
    next: () => Promise<Response>;
}) => Response | null | void | Promise<Response | null | void>;
export interface LoaderExports {
    loader?: (props: LoaderProps) => unknown;
    loaderCache?: (params: RouteParams, request?: Request) => string | {
        key: string;
        ttl?: number;
    } | undefined;
    __oneSearchSchemas?: (() => unknown)[];
}
export interface WebServerModules {
    pages: Record<string, () => Promise<LoaderExports>>;
    api: Record<string, () => Promise<Record<string, Endpoint | undefined>>>;
    middlewares: Record<string, () => Promise<{
        default: Middleware;
    }>>;
}
export interface WebServerRenderer {
    render(props: WebRenderProps): Promise<string>;
    renderStream?(props: WebRenderProps): Promise<ReadableStream>;
}
export type ReadStaticHtml = (path: string) => Promise<Response | null>;
export type ReadStaticLoader = (path: string, request: Request) => Promise<Response>;
export declare function routeBuildKey(route: RouteModule): string;
export {};

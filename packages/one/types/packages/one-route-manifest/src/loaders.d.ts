import type { RouteParams } from "./match.js";
export type LoaderProps<Params extends object = RouteParams, SearchParams extends object | undefined = undefined> = {
    path: string;
    search?: string;
    params: Params;
    request?: Request;
    subdomain?: string;
} & ([SearchParams] extends [object] ? {
    searchParams?: SearchParams;
} : {});
export interface LoaderMatch {
    routeId: string;
    pathname: string;
    params: RouteParams;
    loaderData: unknown;
}
export interface InitialRouteData {
    mode?: 'ssr' | 'ssg' | 'spa' | 'spa-shell';
    loaderProps?: LoaderProps;
    loaderData?: unknown;
    loaderServerData?: unknown;
    matches?: readonly LoaderMatch[];
    routePreloads?: readonly string[];
    css?: readonly string[];
    cssContents?: readonly string[];
    cssInlineCount?: number;
    postRenderData?: Record<string, unknown>;
}
export type LoaderResult = {
    kind: 'data';
    data: unknown;
    layoutData?: Record<string, unknown>;
} | {
    kind: 'redirect';
    path: string;
    status: number;
} | {
    kind: 'error';
    status: number;
    message: string;
    routeId?: string;
    layoutData?: Record<string, unknown>;
};
export declare function encodeReservedFilenameChars(path: string): string;
export declare function toLoaderKey(pathname: string, search: string): string;
export declare function loaderRequestPath({ pathname, search, cacheKey, development, native, refetch, }: {
    pathname: string;
    search?: string;
    cacheKey: string;
    development?: boolean;
    native?: boolean;
    refetch?: number;
}): string;
export declare function parseLoaderRequest(url: URL): {
    pathname: string;
    search: string;
    cacheKey: string;
    native: boolean;
} | undefined;
export declare function frameLoaderResult(result: LoaderResult): {
    kind: 'data';
    data: unknown;
    layoutData?: Record<string, unknown>;
    __oneLoader: number;
} | {
    kind: 'redirect';
    path: string;
    status: number;
    __oneLoader: number;
} | {
    kind: 'error';
    status: number;
    message: string;
    routeId?: string;
    layoutData?: Record<string, unknown>;
    __oneLoader: number;
};
export declare function readLoaderResult(frame: unknown): LoaderResult;
export declare const loaderJSXBrand: unique symbol;
export declare function brandLoaderJSX<T extends object>(envelope: T): T;
export declare function jsonExpression(value: unknown, inline?: boolean): string;
export declare function loaderModuleSource(result: LoaderResult): string;
export declare function nativeLoaderFile(loaderPath: string): string;
export declare function nativeLoaderSource(result: LoaderResult): string;
export declare function readNativeLoader(text: string): unknown;
export declare function routeLoaderData(pageData: unknown, layouts: readonly Pick<LoaderMatch, 'routeId' | 'loaderData'>[], failure?: {
    status: number;
    message?: string;
    routeId?: string;
}): LoaderResult;

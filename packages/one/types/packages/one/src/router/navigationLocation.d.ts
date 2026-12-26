import { type PageRoute, type RouteModule } from "../../../one-route-manifest/src/manifest.js";
import { type RouteParams } from "../../../one-route-manifest/src/match.js";
type Param = string | number | boolean | null | undefined;
export type SearchUpdate = Record<string, Param | readonly Param[]>;
export type NavigationTarget = string | {
    pathname: string;
    params?: SearchUpdate;
};
export declare function layoutInstanceId(layout: RouteModule, params: RouteParams): string;
export declare function resolveHref(href: NavigationTarget): string;
export declare function displayHref(href: string): string;
export declare function applySearchParams(href: string, changes?: Record<string, unknown>): string;
export declare function queryParams(search: string | URLSearchParams): RouteParams;
export declare function getLocation(routes: readonly PageRoute[], href: string, current?: string): {
    href: string;
    pathname: string;
    search: string;
    hash: string;
    params: {
        [x: string]: string | string[];
    };
    match: import("../../../one-route-manifest/src/match.js").RouteMatch<PageRoute> | undefined;
};
export declare function visiblePath(href: string): string;
export declare const external: RegExp;
export declare function isSafeNavigationUrl(href: string): boolean;
export {};

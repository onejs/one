import type { RouteModule } from "./manifest.js";
export type RouteParams = Record<string, string | string[]>;
export interface RouteMatch<T extends RouteModule> {
    route: T;
    params: RouteParams;
}
export declare function decodeRouteSegment(value: string): string;
export declare function matchRoute<T extends RouteModule>(routes: readonly T[], pathname: string, { encodedParams }?: {
    encodedParams?: boolean | undefined;
}): RouteMatch<T> | undefined;

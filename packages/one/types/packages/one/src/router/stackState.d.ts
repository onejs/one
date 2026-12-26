import { type Entry, type Location, type NavigationState } from "./navigation.js";
import type { PageRoute, RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export interface StackFrame {
    key: number;
    name: string;
    entry: Entry;
    depth: number;
    chain: readonly RouteModule[];
}
export declare function routeChain(route: PageRoute): readonly RouteModule[];
export declare function singleRouteChain(route: RouteModule): readonly RouteModule[];
export declare function layoutDepth(chain: readonly RouteModule[], layout: RouteModule): number;
export declare function screenName(layout: RouteModule | undefined, child: RouteModule): string;
export declare function layoutScreenNames(routes: readonly PageRoute[], layout: RouteModule): string[];
export declare function layoutIndexScreenAliases(routes: readonly PageRoute[], layout: RouteModule): Map<string, string>;
export declare function sameParameter(a: RouteParams[string], b: RouteParams[string]): boolean;
export declare function layoutScreenAtLocation(layout: RouteModule, location: Location, currentParams: RouteParams): string | undefined;
export declare function layoutScreens(routes: readonly PageRoute[], layout: RouteModule | undefined, params: RouteParams): Map<string, string>;
export declare function fallbackScreen(routes: readonly PageRoute[], layout: RouteModule, denied: ReadonlyMap<string, unknown>, params: RouteParams, initial?: string): string | undefined;
export declare function stackFrames(state: NavigationState, layout: RouteModule, active: Entry, screenKey?: number): StackFrame[];

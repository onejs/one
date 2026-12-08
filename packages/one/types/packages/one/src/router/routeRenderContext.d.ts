import type { Entry } from "./navigation.js";
import type { Runtime } from "./routeRoot.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export interface RouteScope {
    entry: Entry;
    chain: readonly RouteModule[];
    depth: number;
    screenKey?: number;
    paramDefaults?: RouteParams;
}
export declare const AppContext: import("react").Context<Runtime | null>;
export declare const ScopeContext: import("react").Context<RouteScope | null>;
export declare function useRenderRuntime(): Runtime;
export declare function useRouteScope(): RouteScope | null;

import { type Navigation, type NavigationState } from "./navigation.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export interface NavigationRoute {
    key: string;
    name: string;
    path: string;
    params: RouteParams;
    state?: NavigatorState;
}
export interface NavigatorState {
    key: string;
    type: 'stack';
    stale: false;
    index: number;
    routeNames: string[];
    routes: NavigationRoute[];
}
export declare function rootNavigationState(state: NavigationState): NavigatorState;
export interface NavigationAction {
    type: string;
    target?: string;
    source?: string;
    payload?: {
        name?: string;
        path?: string;
        params?: RouteParams;
        count?: number;
        pop?: boolean;
        merge?: boolean;
    };
}
export declare function dispatchNavigation(navigation: Navigation, action: NavigationAction): void | Promise<void>;

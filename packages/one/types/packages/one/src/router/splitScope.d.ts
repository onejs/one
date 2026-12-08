import type { NavigationOptions, NavigationTarget } from "./navigation.js";
export declare const splitRoot: unique symbol;
export type SplitNavigationOptions = NavigationOptions & {
    [splitRoot]?: string;
};
export type SplitRouteBinding = {
    depth: number;
    detail?: boolean;
    options?(href: NavigationTarget, options?: NavigationOptions): SplitNavigationOptions | undefined;
    back?(): void;
};
export declare const SplitRouteContext: import("react").Context<SplitRouteBinding | null>;
export declare const SplitPathnameContext: import("react").Context<string | undefined>;

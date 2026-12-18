import type { Entry } from "./navigation.js";
import type { Runtime } from "./routeRoot.js";
import type { ColumnVisibility } from "./Split.js";
import type { ScreenEntry } from "./Stack.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export interface RouteScope {
    entry: Entry;
    chain: readonly RouteModule[];
    depth: number;
    screenKey?: number;
    paramDefaults?: RouteParams;
}
export type ScreenInfo = Pick<ScreenEntry, 'key' | 'name' | 'href' | 'params' | 'isFocused' | 'options'>;
export interface ScreenSet {
    screens: ScreenEntry[];
    focused: ScreenEntry;
}
export interface DrawerControls {
    isOpen: boolean;
    open(): void;
    close(): void;
    toggle(): void;
}
export interface SplitControls {
    collapsed: boolean;
    columnVisibility: ColumnVisibility;
    setColumnVisibility(visibility: ColumnVisibility): void;
    toggleSidebar(): void;
}
export interface UseScreenResult extends ScreenInfo {
    screens: ScreenEntry[];
    focused: ScreenEntry | undefined;
    drawer: DrawerControls | undefined;
    split: SplitControls | undefined;
}
export declare const AppContext: import("react").Context<Runtime | null>;
export declare const ScopeContext: import("react").Context<RouteScope | null>;
export declare const ScreenContext: import("react").Context<ScreenInfo | null>;
export declare const NavigatorScreensContext: import("react").Context<ScreenSet | undefined>;
export declare const DrawerControlsContext: import("react").Context<DrawerControls | undefined>;
export declare const SplitControlsContext: import("react").Context<SplitControls | undefined>;
export declare function useRenderRuntime(): Runtime;
export declare function useRouteScope(): RouteScope | null;

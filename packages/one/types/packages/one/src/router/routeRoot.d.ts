import { LoaderStore, type LoaderTransport } from "./loaderStore.js";
import { NavigationSession } from "./navigationSession.js";
import { RouteModuleCache, type RouteModules } from "./routeModules.js";
import { type RouteScope, type ScreenInfo } from "./routeRenderContext.js";
import { type SplitRouteBinding } from "./splitScope.js";
import type { Entry, HistoryEntry, Navigation, Location } from "./navigation.js";
import type { RouteManifest } from "../../../one-route-manifest/src/manifest.js";
import type { InitialRouteData } from "../../../one-route-manifest/src/loaders.js";
import type { ReactNode } from 'react';
export interface AppRuntime {
    loaders: LoaderStore;
    navigation: Navigation;
    modules: RouteModuleCache;
    manifest: RouteManifest;
    hydrateLayoutFirst: boolean;
    onLayoutBoundary?: () => void;
    preload(location: Location, mode?: 'prefetch' | 'code'): Promise<string | undefined>;
    refetch(location: Location): Promise<void>;
}
type RenderRuntime = Omit<AppRuntime, 'navigation'> & {
    session: NavigationSession;
    load(): Promise<AppRuntime>;
    activate(Controller: typeof Navigation): AppRuntime;
};
export type Runtime = AppRuntime | RenderRuntime;
export declare function sessionFor(app: Runtime): NavigationSession;
export declare function loadRuntime(app: Runtime): Promise<AppRuntime>;
export type NavigationSnapshot = ReturnType<Navigation['getSnapshot']>;
export declare const NavigationStateContext: import("react").Context<import("./navigation.js").NavigationState | null>;
export declare const ActiveLocationContext: import("react").Context<Location | null>;
export declare const subscribeToShell: () => () => void;
export declare let activeRuntime: Runtime | undefined;
export declare function subscribeToStore(listener: () => void): () => void;
export declare function refetchLoader(href: string): Promise<void>;
export declare function useNavigationState(): import("./navigation.js").NavigationState;
export declare function useActiveLocation(): Location;
export declare function useIsFocused(): boolean;
export interface RootProps {
    routes: RouteModules;
    manifest?: RouteManifest;
    routeModules?: RouteModuleCache;
    path?: string;
    routerRoot?: string;
    history?: HistoryEntry;
    connect?: (navigation: Navigation) => () => void;
    serverContext?: InitialRouteData;
    isClient?: boolean;
    fallback?: ReactNode;
    loaderTransport?: LoaderTransport;
    prepareRoute?: (location: Location, park?: boolean) => Promise<unknown> | undefined;
    runtime?: AppRuntime;
}
export declare function createManifestRuntime({ routes, manifest, routeModules, path, history, serverContext, loaderTransport, prepareRoute, isClient, }: RootProps & {
    manifest: RouteManifest;
}, load?: <T>(read: () => Promise<T>) => Promise<T>): RenderRuntime;
export declare function RouterRoot({ app, connect, connectSession, isClient, serverContext, fallback, scheduleNavigation, }: Pick<RootProps, 'connect' | 'isClient' | 'serverContext' | 'fallback'> & {
    app: Runtime;
    connectSession?: (session: NavigationSession) => () => void;
    scheduleNavigation?: (update: () => void, immediate?: boolean) => void;
}): import("react").JSX.Element;
export declare function entryScreen(entry: Entry): ScreenInfo;
export declare const RouteView: import("react").MemoExoticComponent<({ entry, chain, depth, screenKey, paramDefaults, focused, splitColumn, screen: screenInfo, children, }: RouteViewProps) => import("react").JSX.Element | null>;
export type RouteViewProps = RouteScope & {
    focused?: boolean;
    children?: ReactNode;
    splitColumn?: SplitRouteBinding;
    screen?: ScreenInfo;
};
export {};

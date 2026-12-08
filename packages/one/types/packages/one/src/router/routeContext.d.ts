import { subscribeToStore, type AppRuntime, type RootProps, type Runtime } from "./routeRoot.js";
export { useRouteScope, type RouteScope } from "./routeRenderContext.js";
export { ActiveLocationContext, RouterRoot, RouteView, useActiveLocation, useIsFocused, useNavigationState, type AppRuntime, type RootProps, type RouteViewProps, } from "./routeRoot.js";
import { Navigation, type Entry, type Location, type LoadingState, type NavigationOptions, type NavigationTarget } from "./navigation.js";
import { type NavigationAction, type NavigatorState } from "./navigationState.js";
import { type SitemapType } from "./sitemap.js";
import type { RouteModules } from "./routeModules.js";
import type { Href } from "./routeTypes.js";
import type { ValidationState as RouteValidationState } from "./validateParams.js";
import type { ComponentType, ReactNode } from 'react';
export declare function useAppRuntime(): AppRuntime;
export declare function useValidationState(): RouteValidationState;
export declare function useSitemap(): SitemapType | null;
export declare function useIsRestored(): boolean;
export declare function isInterceptedNavigation(): boolean;
export declare function closeIntercept(): boolean;
interface NavigationContainerRef {
    readonly current: NavigationContainerRef | null;
    isReady(): boolean;
    getRootState(): NavigatorState | undefined;
    canGoBack(): boolean;
    goBack(): void;
    dispatch(action: NavigationAction): void;
}
export declare function useNavigationContainerRef(): NavigationContainerRef;
export declare function subscribeToRootState(navigation: Navigation, listener: (state: NavigatorState) => void): () => void;
export declare function redirect(path: Href, _status?: number): void;
export declare const router: {
    push: (...args: Parameters<Navigation['push']>) => Promise<void>;
    replace: (...args: Parameters<Navigation['replace']>) => Promise<void>;
    navigate: (...args: Parameters<Navigation['navigate']>) => Promise<void>;
    back: () => void;
    canGoBack: () => boolean;
    canDismiss: () => boolean;
    dismiss: (count?: number) => void;
    dismissAll: () => void;
    clearHistory: () => void;
    setParams: (...args: Parameters<Navigation['setParams']>) => Promise<void>;
    subscribe: (listener: (state: NavigatorState) => void) => () => void;
    onLoadState: (listener: (state: LoadingState) => void) => () => void;
};
declare function linkTo(href: NavigationTarget, event?: string, options?: NavigationOptions): Promise<void>;
export declare const routerStore: {
    navigationRef: NavigationContainerRef;
    navigate: (href: NavigationTarget, options?: NavigationOptions | undefined) => Promise<void>;
    push: (href: NavigationTarget, options?: NavigationOptions | undefined) => Promise<void>;
    replace: (href: NavigationTarget, options?: NavigationOptions | undefined) => Promise<void>;
    goBack: () => void;
    canGoBack: () => boolean;
    dismiss: (count?: number) => void;
    dismissAll: () => void;
    canDismiss: () => boolean;
    setParams: (params?: import("./navigationLocation.js").SearchUpdate | undefined) => Promise<void>;
    subscribeToStore: typeof subscribeToStore;
    subscribeToCommit: typeof subscribeToCommit;
    subscribeToRootState: (listener: (state: NavigatorState) => void) => () => void;
    subscribeToLoadingState: (listener: (state: LoadingState) => void) => () => void;
    readonly rootState: NavigatorState | undefined;
    readonly routeInfo: RouteInfo | undefined;
    rootStateSnapshot: () => NavigatorState | undefined;
    routeInfoSnapshot: typeof routeInfoSnapshot;
    snapshot: typeof routerSnapshot;
    useOneRouter: typeof useOneRouter;
    useStoreRootState: typeof useStoreRootState;
    useStoreRouteInfo: typeof useStoreRouteInfo;
    getValidationState: typeof routerValidationSnapshot;
    subscribeToValidationState: typeof subscribeToValidationState;
    useValidationState: typeof useValidationState;
    preloadRoute(href: string, injectCSS?: boolean): Promise<string | undefined> | undefined;
    linkTo: typeof linkTo;
};
interface RouteInfo {
    unstable_globalHref: string;
    pathname: string;
    readonly params: Location['params'];
    segments: string[];
    isIndex: boolean;
}
declare function routeInfoSnapshot(): RouteInfo | undefined;
interface RouterSnapshot {
    rootState: NavigatorState | undefined;
    routeInfo: RouteInfo | undefined;
    navigationRef: NavigationContainerRef;
    linkTo: typeof linkTo;
}
declare function routerSnapshot(runtime?: Runtime | undefined): RouterSnapshot;
declare function useStoreRootState(): NavigatorState | undefined;
declare function useStoreRouteInfo(): RouteInfo | undefined;
declare function useOneRouter(): RouterSnapshot;
export declare namespace routerStore {
    type ValidationState = RouteValidationState;
}
declare function routerValidationSnapshot(): RouteValidationState;
declare function subscribeToCommit(listener: (entry: Entry) => void): () => void;
declare function subscribeToValidationState(listener: (state: RouteValidationState) => void): () => void;
export type NativeRootWrapper = ComponentType<{
    children: ReactNode;
}>;
export declare function normalizeRouteModules(routes: RouteModules, routerRoot?: string): RouteModules;
export declare function createRouterRuntime(props: RootProps): AppRuntime;
export declare function Root({ routes, manifest, routeModules, path, routerRoot, history, connect, serverContext, isClient, fallback, loaderTransport, prepareRoute, runtime, scheduleNavigation, }: RootProps & {
    scheduleNavigation?: (update: () => void, immediate?: boolean) => void;
}): import("react").JSX.Element;
export declare function Slot(): string | number | bigint | boolean | import("react").JSX.Element | Iterable<ReactNode> | Promise<string | number | bigint | boolean | Iterable<ReactNode> | import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | import("react").ReactPortal | null | undefined> | null | undefined;
export declare function NamedSlot({ name, layoutContextKey, children, }: {
    name: string;
    layoutContextKey?: string;
    children?: ReactNode;
}): string | number | bigint | boolean | import("react").JSX.Element | Iterable<ReactNode> | Promise<string | number | bigint | boolean | Iterable<ReactNode> | import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | import("react").ReactPortal | null | undefined> | null | undefined;

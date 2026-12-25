import { type ComponentType, type PropsWithChildren, type ReactNode } from 'react';
import type { HydrateMode } from "./earlyLinkTaps.js";
import type { ParamValidator, RouteValidationFn } from "./validateParams.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export interface ErrorRouteInfo {
    pathname?: string;
    routeName?: string;
    params?: RouteParams;
    errorType?: 'render' | 'loader' | 'hydration';
    componentStack?: string;
}
export interface ErrorBoundaryProps {
    error: Error;
    retry(): Promise<void>;
    route?: ErrorRouteInfo;
}
export type RouteRestore = boolean | ((saved: {
    pathname: string;
    params: RouteParams;
}) => boolean | string | null | undefined);
export interface SuspenseFallbackProps {
    route: string;
    params: RouteParams;
}
interface LoadedRoute {
    default?: ComponentType<PropsWithChildren>;
    loader?: unknown;
    validateParams?: ParamValidator;
    validateRoute?: RouteValidationFn;
    ErrorBoundary?: ComponentType<ErrorBoundaryProps>;
    unstable_settings?: {
        initialRouteName?: string;
        [group: string]: unknown;
    };
    restore?: RouteRestore;
    hydrate?: HydrateMode;
    SuspenseFallback?: ComponentType<SuspenseFallbackProps>;
}
export declare const routeName: (file: string) => string;
export type RouteModules = Record<string, (prefetch?: () => boolean) => LoadedRoute | Promise<LoadedRoute>>;
export declare class RouteModuleCache {
    #private;
    constructor(modules: RouteModules);
    getLoaded(file: string): LoadedRoute | undefined;
    getPreloaded(route: {
        file: string;
        layouts: readonly RouteModule[];
    }): LoadedRoute[] | undefined;
    load(file: string, prefetch?: boolean): Promise<LoadedRoute>;
    preload(route: {
        file: string;
        layouts: readonly RouteModule[];
    }, prefetch?: boolean): Promise<LoadedRoute[]>;
    loadDocument(file: string): Promise<ComponentType<{
        children?: ReactNode | undefined;
    }>>;
    suspenseFallback(chain: readonly RouteModule[], depth: number): ComponentType<SuspenseFallbackProps> | undefined;
    view(file: string): import("react").ComponentClass<{
        children?: ReactNode | undefined;
    }, any> | import("react").ComponentClass<{}, any> | import("react").FunctionComponent<{
        children?: ReactNode | undefined;
    }> | import("react").LazyExoticComponent<import("react").ComponentClass<{
        children?: ReactNode | undefined;
    }, any> | import("react").ComponentClass<{}, any> | import("react").FunctionComponent<{
        children?: ReactNode | undefined;
    }> | (() => import("react").JSX.Element)> | (() => import("react").JSX.Element);
}
export {};

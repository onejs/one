import { type EffectCallback } from 'react';
import { type Value } from "../platform/values.js";
import { dispatchNavigation, type NavigationAction, type NavigatorState } from "./navigationState.js";
import { type UseScreenResult } from "./routeRenderContext.js";
import type { Navigation, NavigationEvent, NavigationOptions, NavigationTarget } from "./navigation.js";
import type { RouteType, StandardSchemaV1 } from "./routeTypes.js";
import type { SearchParamsOptions, UseSearchParamsSchemaResult } from "./searchParamsTypes.js";
import type { ScreenOptions } from "./Stack.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { LoaderProps } from "../../../one-route-manifest/src/loaders.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export declare function useScreen(): UseScreenResult;
export declare function useRouter(): {
    push: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    replace: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    navigate: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    back: () => void;
    canGoBack: () => boolean;
    dismiss: (count?: number) => void;
    dismissAll: () => void;
    clearHistory: () => void;
    canDismiss: () => boolean;
    setParams: (params?: import("./navigationLocation.js").SearchUpdate) => Promise<void>;
    subscribe: (listener: (state: NavigatorState) => void) => () => void;
    onLoadState: (listener: (state: import("./navigation.js").LoadingState) => void) => () => void;
};
export declare function useFocusEffect(effect: EffectCallback, dependencies?: readonly unknown[]): void;
export declare function usePathname(): string;
export type RouteValues = Readonly<{
    pathname: Value<string>;
    href: Value<string>;
    params: Value<RouteParams>;
}>;
export declare function useRouteValues(): RouteValues;
export declare function useScrollGroup(groupPath?: string): void;
export declare function useUnstableGlobalHref(): string;
export declare function useSegments<TSegments extends string[] = string[]>(): TSegments;
export declare function useParams<T extends object = RouteParams>(): Partial<T>;
export declare function useActiveParams<T extends object = RouteParams>(): Partial<T>;
export declare const useGlobalSearchParams: typeof useActiveParams;
export declare const useLocalSearchParams: typeof useParams;
export declare function useRootNavigationState(): NavigatorState;
type NavigationEventFor<Type extends string> = Extract<NavigationEvent, {
    type: Type;
}>;
type NavigateRoute = {
    (name: string, params?: RouteParams, options?: {
        merge?: boolean;
        pop?: boolean;
    }): ReturnType<typeof dispatchNavigation>;
    (href: NavigationTarget, options?: NavigationOptions): ReturnType<Navigation['navigate']>;
};
export type NavigationView = Pick<Navigation, 'canGoBack' | 'setParams'> & {
    navigate: NavigateRoute;
    push: NavigateRoute;
    replace: NavigateRoute;
    goBack: Navigation['back'];
    clearHistory(): void;
    setOptions(options: ScreenOptions): void;
    getState(): NavigatorState;
    getId(): string | undefined;
    getParent<T = NavigationView>(id?: string): T | undefined;
    isFocused(): boolean;
    dispatch(action: NavigationAction): void;
    addListener<Type extends string>(event: Type, listener: (event: NavigationEventFor<Type>) => void): () => void;
};
export declare function navigationView(navigation: Navigation, chain: readonly RouteModule[], level: number, localDepth: number, key: number | undefined, focused: boolean): NavigationView;
export declare function useNavigation<T = NavigationView>(parent?: string): T;
export declare function useLayoutNavigation(): NavigationView;
export declare function createRoute<Path extends string = string>(): {
    useParams: () => Partial<RouteType<Path> extends {
        Params: infer Value extends object;
    } ? Value : RouteParams>;
    useActiveParams: () => Partial<RouteType<Path> extends {
        Params: infer Value extends object;
    } ? Value : RouteParams>;
    createLoader: <T>(loader: (props: LoaderProps<RouteType<Path> extends {
        Params: infer Value extends object;
    } ? Value : RouteParams>) => T) => (props: LoaderProps<RouteType<Path> extends {
        Params: infer Value extends object;
    } ? Value : RouteParams>) => T;
};
export declare class SearchValidationError extends Error {
    readonly issues: unknown[];
    readonly routerCode = "VALIDATE_SEARCH";
    constructor(message: string, issues?: unknown[]);
}
export declare function useSearchParams(options?: SearchParamsOptions): URLSearchParams;
export declare function useSearchParams<Schema extends StandardSchemaV1<unknown, object>>(schema: Schema, options?: SearchParamsOptions): UseSearchParamsSchemaResult<Schema>;
export {};

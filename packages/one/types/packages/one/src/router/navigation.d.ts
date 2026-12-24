import { type PageRoute, type RouteManifest } from "../../../one-route-manifest/src/manifest.js";
import { type RouteMatch, type RouteParams } from "../../../one-route-manifest/src/match.js";
import { NavigationSession, sessionKey } from "./navigationSession.js";
import type { NavigationTransition, TransitionBlocker } from "./blockerTypes.js";
import type { NavigationTarget, SearchUpdate } from "./navigationLocation.js";
import type { RouteModuleCache } from "./routeModules.js";
import type { ScreenOptions } from "./Stack.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { InitialRouteData } from "../../../one-route-manifest/src/loaders.js";
export type { NavigationTarget, SearchUpdate } from "./navigationLocation.js";
export type ScrollPolicy = boolean | 'restore';
export type NavigationOptions = {
    scroll?: boolean;
    scrollGroup?: string;
    mask?: {
        href: NavigationTarget;
        unmaskOnReload?: boolean;
    };
    zoom?: string;
};
export interface Location {
    href: string;
    pathname: string;
    search: string;
    hash: string;
    params: RouteParams;
    match?: RouteMatch<PageRoute>;
}
export declare function routeParamsWithDefaults(params: RouteParams, defaults?: RouteParams): RouteParams;
export interface Entry {
    key: number;
    location: Location;
    tabEntryKey?: number;
    layoutKeys?: ReadonlyMap<string, number>;
    intercept?: {
        background: Entry;
        owner: string;
        slot: string;
    };
    zoom?: string;
    splitRoot?: string;
}
type RouteEventData = {
    transitionStart: {
        closing: boolean;
    };
    transitionEnd: {
        closing: boolean;
    };
    gestureCancel: undefined;
    sheetDetentChange: {
        index: number;
        stable: boolean;
    };
    tabPress: undefined;
};
export type RouteEvent = {
    [Type in keyof RouteEventData]: {
        type: Type;
        data: RouteEventData[Type];
    };
}[keyof RouteEventData];
type BasicNavigationEvent = {
    [Type in 'state' | 'focus' | 'blur' | 'beforeRemove']: {
        type: Type;
    };
}['state' | 'focus' | 'blur' | 'beforeRemove'];
export type NavigationEvent = (BasicNavigationEvent | RouteEvent) & {
    target?: string;
    defaultPrevented?: boolean;
    preventDefault?(): void;
};
type RouteEventListener = (event: RouteEvent & {
    target: string;
}) => void;
export type LoadingState = 'loading' | 'loaded';
export interface NavigationState {
    index: number;
    entries: readonly Entry[];
    routes: readonly PageRoute[];
}
export interface HistoryEntry {
    key: number;
    index: number;
    href: string;
    visibleHref: string;
    unmaskOnReload?: boolean;
    scroll?: boolean;
    scrollGroup?: string;
}
export interface NavigationHost {
    push?(entry: HistoryEntry): void;
    replace?(entry: HistoryEntry): void;
    go?(delta: number, undo?: true): void;
    commit?(entry: Entry): void;
    open(href: string): void;
}
type NativeTabSelection = (from: Location, to: Location) => Promise<boolean> | undefined;
type ScreenIdentity = (location: Location) => string | undefined;
export type TabsBack = () => (() => void) | undefined;
export { applySearchParams, displayHref, queryParams, resolveHref, } from "./navigationLocation.js";
export declare class Navigation {
    #private;
    private readonly prepare?;
    private readonly modules?;
    get [sessionKey](): NavigationSession;
    getStagedCard: () => {
        entry: Entry;
        source: Entry;
        ready: boolean;
    } | undefined;
    subscribeStagedCard: (listener: () => void) => () => void;
    stageCard(href: string, phase: 'prepare' | 'ready' | 'cancel'): void;
    constructor(manifest: RouteManifest, href: string, initialHistory?: HistoryEntry, prepare?: ((location: Location) => string | undefined | Promise<string | undefined>) | undefined, modules?: RouteModuleCache | undefined, initial?: InitialRouteData, session?: NavigationSession);
    getSnapshot: () => NavigationState;
    consumeImmediatePublish(): boolean;
    subscribe: (listener: () => void) => () => void;
    registerScrollPolicy(policy: ScrollPolicy): () => void;
    scrollPolicy(): ScrollPolicy | undefined;
    registerScrollGroup(pathname: string): () => void;
    scrollGroup(pathname: string): string | undefined;
    getValidationState: () => import("./validateParams.js").ValidationState;
    subscribeValidation: (listener: () => void) => () => void;
    onLoadState: (listener: (state: LoadingState) => void) => () => void;
    subscribeBlocker(blocker: TransitionBlocker): () => void;
    registerTabsBack(layout: RouteModule, back: TabsBack): () => void;
    tabsBack(layout: RouteModule): TabsBack | undefined;
    subscribeNativeTabSelection(select: NativeTabSelection): () => void;
    registerImmediateLayout(layout: string): () => void;
    registerScreenIdentity(identify: ScreenIdentity): () => void;
    screenIdentity(location: Location): {
        identify: ScreenIdentity;
        id: string;
    } | undefined;
    get hasBlockers(): boolean;
    blockTransition(historyAction: NavigationTransition['historyAction'], nextLocation: string, proceed: () => Promise<void>): boolean;
    subscribeBeforeRemove(key: number, listener: (event: NavigationEvent) => void): () => void;
    mayHoldRemoval(key: number): boolean;
    subscribeNativeBlocker(key: number, blocker: TransitionBlocker): () => void;
    getNativeRemovalPolicy: () => ReadonlySet<number>;
    subscribeNativeRemovalPolicy: (listener: () => void) => () => void;
    subscribeRemovalHold(listener: () => void): () => void;
    subscribeRouteEvent(key: number, listener: RouteEventListener): () => void;
    emitRouteEvent(key: number, event: RouteEvent): void;
    subscribeOptions: (listener: () => void) => () => void;
    getScreenOptions(layout: string | undefined): ReadonlyMap<number, ScreenOptions>;
    setOptions(key: number, layout: string | undefined, options: ScreenOptions): void;
    attach(host: NavigationHost): () => void;
    restore(href: string, history?: HistoryEntry): Promise<void>;
    resolve(href: NavigationTarget, from?: string): {
        href: string;
        pathname: string;
        search: string;
        hash: string;
        params: {
            [x: string]: string | string[];
        };
        match: RouteMatch<PageRoute> | undefined;
    } | undefined;
    entry(): Entry;
    provisionalEntry(location: Location): Entry;
    markRestoredLaunch(): void;
    isRestoredLaunch(): boolean;
    settledRevision(): number | undefined;
    seedBackStack(locations: readonly Location[]): void;
    commit(entry: Entry): void;
    isCommitted(entry: Entry): boolean;
    subscribeToCommit(listener: (entry: Entry) => void): () => void;
    canGoBack: () => boolean;
    canDismiss: () => boolean;
    back: () => void;
    dismiss: (count?: number) => void;
    completeNativeDismiss(count: number): void;
    dismissAll: () => void;
    clearHistory: (layout?: RouteModule) => void;
    push: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    selectTab(href: string, restore?: Entry, immediate?: boolean): Promise<void>;
    discardInactiveTabEntries(keys: ReadonlySet<number>): void;
    dismissTabEntries(removedKeys: ReadonlySet<number>, targetEntry: Entry, completedNatively: boolean): void;
    replace: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    navigate: (href: NavigationTarget, options?: NavigationOptions) => Promise<void>;
    replaceCurrent: (href: NavigationTarget) => Promise<void>;
    setParams: (params?: SearchUpdate) => Promise<void>;
    updateSearch: (params: Record<string, unknown>, replace: boolean, from?: string) => Promise<void>;
    cancelPending(): void;
}

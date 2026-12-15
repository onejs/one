import type { Entry, HistoryEntry, Navigation, NavigationHost, NavigationState } from "./navigation.js";
import type { ValidationState } from "./validateParams.js";
import type { RouteManifest } from "../../../one-route-manifest/src/manifest.js";
import type { InitialRouteData } from "../../../one-route-manifest/src/loaders.js";
export declare const sessionKey: unique symbol;
export declare function subscribe<T>(listeners: Set<T>, listener: T): () => void;
export declare class NavigationSession {
    #private;
    readonly history?: HistoryEntry | undefined;
    active?: Navigation;
    state: NavigationState;
    host?: NavigationHost;
    immediate: boolean;
    readonly focusMemory: Map<number, WeakRef<HTMLElement>>;
    getValidationState: () => ValidationState;
    subscribeValidation: (listener: () => void) => () => void;
    setValidation(state: ValidationState): void;
    resolve(href: string, from?: string): {
        href: string;
        pathname: string;
        search: string;
        hash: string;
        params: {
            [x: string]: string | string[];
        };
        match: import("../../../one-route-manifest/src/match.js").RouteMatch<import("../../../one-route-manifest/src/manifest.js").PageRoute> | undefined;
    } | undefined;
    constructor(manifest: RouteManifest, href: string, history?: HistoryEntry | undefined, initial?: Pick<InitialRouteData, 'mode' | 'matches'>);
    getSnapshot: () => NavigationState;
    entry(): Entry;
    subscribe: (listener: () => void) => () => void;
    notify(): void;
    consumeImmediatePublish(): boolean;
    attach(host: NavigationHost): () => void;
    commit(entry: Entry): void;
    isCommitted(entry: Entry): boolean;
    subscribeToCommit(listener: (entry: Entry) => void): () => void;
}

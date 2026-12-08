import { type Lane } from "./lanes.js";
export type RenderHook = 'useState' | 'useReducer' | 'useSyncExternalStore' | 'useContext' | 'useLayoutEffect' | 'useDeferredValue' | 'useActionState' | 'useOptimistic' | 'useTransition';
export type RenderTrigger = 'update' | 'input' | 'flushSync' | 'useLayoutEffect' | 'root.render' | 'context' | 'store consistency' | 'render';
export type RenderCause = {
    hook: RenderHook | null;
    trigger: RenderTrigger;
    interaction: boolean;
};
export type ComponentReparent = {
    subtree: number;
    previousParent: string;
    nextParent: string;
    keyChanged: boolean;
};
export type ComponentRender = RenderCause & {
    name: string;
    lane: Lane;
    ms: number;
    reparent?: ComponentReparent;
};
export type RenderHighlight = {
    nodeId: number;
    kind: 'sync' | 'slow' | 'transition';
    ms: number;
    label: string;
    container: boolean;
};
export declare function renderKind(render: ComponentRender): RenderHighlight['kind'];
export type RenderDiagnostics<I, C> = {
    active(): boolean;
    interactionActive(container: C): boolean;
    highlightNodeId?: (instance: I) => number | undefined;
    highlightsEnabled?: () => boolean;
    commit(container: C, renders: ComponentRender[], highlights: RenderHighlight[]): void;
};
export declare function isInputEventType(type: string): boolean;
export declare function isDiscreteInputEvent(event: {
    type: string;
    isTrusted: boolean;
}): boolean;
export declare function runWithInput<T>(work: () => T): T;
export declare function isInputActive(): boolean;

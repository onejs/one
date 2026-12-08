export type PopupSnapshot<Payload> = {
    open: boolean;
    disabled: boolean;
    activeId: string | undefined;
    payload: Payload | undefined;
    popupId: string | undefined;
    anchorName: string | undefined;
};
export type PopupRootEvents = {
    open: (triggerId: string) => void;
    close: () => void;
};
type TriggerEntry<Payload> = {
    element: HTMLElement | null;
    payload: Payload | undefined;
};
export declare class PopupStore<Payload, Events extends PopupRootEvents> {
    snapshot: PopupSnapshot<Payload>;
    triggers: Map<string, TriggerEntry<Payload>>;
    root: Events | null;
    listeners: Set<() => void>;
    subscribe: (listener: () => void) => () => void;
    get: () => PopupSnapshot<Payload>;
    set(patch: Partial<PopupSnapshot<Payload>>): void;
    register(id: string): () => void;
    setElement(id: string, element: HTMLElement | null): void;
    setPayload(id: string, payload: Payload | undefined): void;
    emit(): void;
    attach(root: Events): () => void;
}
export declare class PopupHandle<Payload, Events extends PopupRootEvents> {
    #private;
    static storeOf<Payload, Events extends PopupRootEvents>(handle: PopupHandle<Payload, Events>): PopupStore<Payload, Events>;
    open(triggerId: string): void;
    close(): void;
    get isOpen(): boolean;
}
export declare const storeOf: typeof PopupHandle.storeOf;
export declare function useSharedTrigger<Payload, Events extends PopupRootEvents>(store: PopupStore<Payload, Events>, id: string, payload: Payload | undefined): {
    snapshot: PopupSnapshot<Payload>;
    active: boolean;
    open: boolean;
    setElement: import("react").Dispatch<import("react").SetStateAction<HTMLElement | null>>;
};
export {};

import { type ReactElement, type ReactNode, type RefObject } from 'react';
import { type PartProps } from "../parts.js";
import { type GlideFrom } from "./glide.js";
import { type PopoverEngine, type PopupSide } from "./popover.js";
import { PopupHandle, type PopupRootEvents, type PopupSnapshot, type PopupStore } from "./popupHandle.js";
type Previous = {
    nodes: Node[];
    width: number;
    height: number;
    direction?: string;
    key?: number;
};
export type SharedPopup<Payload, Events extends PopupRootEvents> = {
    store: PopupStore<Payload, Events>;
    snapshot: PopupSnapshot<Payload>;
    previous: Previous | null;
    moveTo: (id: string, show: () => void, from?: HTMLElement | null, fromSnapshot?: GlideFrom | null) => void;
    registerViewport: (capture: () => Previous | null) => () => void;
    popupElement: RefObject<HTMLElement | null>;
};
export declare function useSharedPopup<Payload, Events extends PopupRootEvents>({ handle, engine, popupElement, disabled, placementAnchor, }: {
    handle: PopupHandle<Payload, Events> | undefined;
    engine: Pick<PopoverEngine<string>, 'open' | 'popupId' | 'anchorName' | 'place' | 'triggerRef'>;
    popupElement: RefObject<HTMLElement | null>;
    disabled: boolean;
    placementAnchor?: () => HTMLElement | null;
}): SharedPopup<Payload, Events>;
export type ViewportState = {
    activationDirection: string | undefined;
    transitioning: boolean;
    instant: boolean;
};
export declare function useViewport(shared: Pick<SharedPopup<unknown, PopupRootEvents>, 'registerViewport' | 'previous'> & {
    activeId: string | undefined;
    instant: boolean;
}, { children, ...props }: PartProps<ViewportState> & {
    children?: ReactNode;
}): ReactElement;
export declare function usePopupArrow({ open, activeId, side, popupElement, triggerRef, }: {
    open: boolean;
    activeId: string | undefined;
    side: PopupSide | undefined;
    popupElement: RefObject<HTMLElement | null>;
    triggerRef: RefObject<HTMLElement | null>;
}): import("react").Dispatch<import("react").SetStateAction<HTMLElement | null>>;
export {};

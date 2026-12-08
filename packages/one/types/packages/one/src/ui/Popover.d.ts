import { type MouseEvent, type PointerEvent, type ReactNode, type Ref } from 'react';
import { type PartProps } from "./parts.js";
import { type ChangeDetails } from "./primitives/changeDetails.js";
import { type PopupAlign, type PopupPresentation, type PopupSide } from "./primitives/popover.js";
import { type PopoverAnchor } from "./primitives/popoverAnchor.js";
import { PopupHandle } from "./primitives/popupHandle.js";
import { type ViewportState } from "./primitives/sharedPopup.js";
export type PopoverOpenChangeReason = 'trigger-press' | 'trigger-hover' | 'outside-press' | 'escape-key' | 'close-press' | 'imperative-action';
export type PopoverOpenChangeDetails = ChangeDetails<PopoverOpenChangeReason>;
export type PopoverActions = {
    close: () => void;
};
export type PopoverSide = PopupSide;
export type PopoverAlign = PopupAlign;
export type PopoverPresentation = PopupPresentation;
export type { PopoverAnchor } from "./primitives/popoverAnchor.js";
type HoverOptions = {
    openOnHover: boolean;
    delay: number;
    closeDelay: number;
};
type RootEvents = {
    enter: (id: string, event: PointerEvent<HTMLElement>, own: HoverOptions) => void;
    rest: (id: string, event: PointerEvent<HTMLElement>, own: HoverOptions) => void;
    leave: (event: PointerEvent<HTMLElement>, own: HoverOptions) => void;
    press: (id: string, event: MouseEvent<HTMLElement>) => void;
    touch: (touch: boolean) => void;
    open: (id: string) => void;
    close: () => void;
};
export declare class Handle<Payload> extends PopupHandle<Payload, RootEvents> {
}
export declare function createHandle<Payload>(): Handle<Payload>;
export type PopoverRootProps<Payload> = {
    handle?: Handle<Payload>;
    open?: boolean;
    anchor?: PopoverAnchor | null;
    disableFocus?: boolean;
    presentation?: PopoverPresentation;
    onOpenChange?: (open: boolean, details: PopoverOpenChangeDetails) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    actionsRef?: Ref<PopoverActions>;
    children?: ReactNode | ((state: {
        payload: Payload | undefined;
    }) => ReactNode);
};
export declare function Root<Payload>({ handle, open, anchor, disableFocus, presentation, onOpenChange, onOpenChangeComplete, actionsRef, children, }: PopoverRootProps<Payload>): import("react").JSX.Element;
export type TriggerState = {
    open: boolean;
    disabled: boolean;
};
export type PopoverTriggerProps<Payload> = PartProps<TriggerState> & {
    handle?: Handle<Payload>;
    payload?: Payload;
    openOnHover?: boolean;
    delay?: number;
    closeDelay?: number;
};
export declare function Trigger<Payload>({ handle, payload, openOnHover, delay, closeDelay, disabled, id: ownId, ...props }: PopoverTriggerProps<Payload>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export type PopupState = {
    open: boolean;
    side: PopoverSide | undefined;
    align: PopoverAlign | undefined;
};
export declare function Popup({ id, side, align, sideOffset, alignOffset, collisionPadding, flip, ...props }: PartProps<PopupState> & {
    side?: PopoverSide;
    align?: PopoverAlign;
    sideOffset?: number;
    alignOffset?: number;
    collisionPadding?: number;
    flip?: boolean;
}): import("react").JSX.Element;
export type PopoverViewportState = ViewportState;
export declare function Viewport(props: PartProps<PopoverViewportState> & {
    children?: ReactNode;
}): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Arrow(props: PartProps<PopupState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | null;
export declare function Title(props: PartProps<object>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Description(props: PartProps<object>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Close(props: PartProps<object>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;

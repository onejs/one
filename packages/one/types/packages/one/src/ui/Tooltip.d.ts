import { type FocusEvent, type PointerEvent, type ReactNode } from 'react';
import { type PartProps } from "./parts.js";
import { type PopupAlign, type PopupSide } from "./primitives/popover.js";
import { PopupHandle } from "./primitives/popupHandle.js";
import { type ViewportState } from "./primitives/sharedPopup.js";
import { type TooltipDelays, type TooltipProviderProps, type TooltipRootOwnProps } from "./tooltipTypes.js";
export type { TooltipActions, TooltipOpenChangeDetails, TooltipOpenChangeReason, } from "./tooltipTypes.js";
export declare function Provider({ delay, closeDelay, restDelay, timeout, children, }: TooltipProviderProps): import("react").JSX.Element;
type RootEvents = {
    enter: (id: string, event: PointerEvent<HTMLElement>, own: TooltipDelays) => void;
    rest: (id: string, event: PointerEvent<HTMLElement>, own: TooltipDelays) => void;
    leave: (event: PointerEvent<HTMLElement>, own: TooltipDelays) => void;
    focus: (id: string, event: FocusEvent<HTMLElement>) => void;
    blur: (event: FocusEvent<HTMLElement>) => void;
    press: (event: PointerEvent<HTMLElement>) => void;
    open: (id: string) => void;
    close: () => void;
};
export declare class Handle<Payload> extends PopupHandle<Payload, RootEvents> {
}
export declare function createHandle<Payload>(): Handle<Payload>;
export type TooltipRootProps<Payload> = Omit<TooltipRootOwnProps, 'children'> & {
    handle?: Handle<Payload>;
    children?: ReactNode | ((state: {
        payload: Payload | undefined;
    }) => ReactNode);
};
export declare function Root<Payload>({ handle, delay: rootDelay, closeDelay: rootCloseDelay, restDelay: rootRestDelay, onOpenChange, onOpenChangeComplete, actionsRef, disabled, disableHoverablePopup, children, }: TooltipRootProps<Payload>): import("react").JSX.Element;
export type TooltipTriggerState = {
    open: boolean;
    disabled: boolean;
};
export type TooltipTriggerProps<Payload> = PartProps<TooltipTriggerState> & TooltipDelays & {
    handle?: Handle<Payload>;
    payload?: Payload;
};
export declare function Trigger<Payload>({ handle, payload, delay, closeDelay, restDelay, id: ownId, ...props }: TooltipTriggerProps<Payload>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export type TooltipPopupState = {
    open: boolean;
    instant: boolean;
    side: PopupSide | undefined;
    align: PopupAlign | undefined;
};
export declare function Popup({ side, align, sideOffset, alignOffset, collisionPadding, ...props }: PartProps<TooltipPopupState> & {
    side?: PopupSide;
    align?: PopupAlign;
    sideOffset?: number;
    alignOffset?: number;
    collisionPadding?: number;
}): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export type TooltipViewportState = ViewportState;
export declare function Viewport(props: PartProps<TooltipViewportState> & {
    children?: ReactNode;
}): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Arrow(props: PartProps<TooltipPopupState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;

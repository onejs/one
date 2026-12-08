
import { type Ref, type RefObject, type SyntheticEvent } from 'react';
import { type ChangeDetails } from "./changeDetails.js";
import type { CSSProperties } from "../../jsx.js";

export type PopupSide = 'top' | 'bottom' | 'inline-start' | 'inline-end';
export type PopupPresentation = 'popup' | 'sheet' | 'adaptive';
export declare function useSheetPresentation(presentation?: PopupPresentation): boolean;
export type PopupAlign = 'start' | 'center' | 'end';
export type PopoverEngine<Reason extends string> = {
    open: boolean;
    sheet: boolean;
    closeSheet: (reason: Reason, event: Event | undefined) => boolean;
    sheetSettled: (open: boolean) => void;
    side: PopupSide | undefined;
    align: PopupAlign | undefined;
    triggerId: string;
    setTriggerId: (id: string | undefined) => void;
    popupId: string;
    setPopupId: (id: string | undefined) => void;
    anchorName: string;
    triggerRef: RefObject<HTMLElement | null>;
    popupRef: Ref<HTMLElement>;
    place: () => void;
    setReturnFocus: (element: HTMLElement | null) => void;
    setPending: (reason: Reason, event: SyntheticEvent | Event | undefined) => void;
    show: (reason: Reason, event: SyntheticEvent | undefined) => void;
    close: (reason: Reason, event: SyntheticEvent | undefined) => void;
    holdThroughLift: () => void;
};
export declare function showPopoverSafely(element: HTMLElement, source: HTMLElement | undefined, canStillShow: () => boolean, onAttempt?: () => () => void, retried?: boolean): void;
export declare function usePopoverEngine<Reason extends string>({ open: controlledOpen, openReason, dismissReason, onOpenChange, onOpenChangeComplete, focusOnOpen, returnFocus: returnsFocus, sheet, }: {
    open?: boolean;
    sheet?: boolean;
    openReason: Reason;
    dismissReason: Reason;
    onOpenChange?: (open: boolean, details: ChangeDetails<Reason>) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    focusOnOpen: (popup: HTMLElement) => void;
    returnFocus?: boolean;
}): PopoverEngine<Reason>;
export type PopupPlacement = {
    side: PopupSide;
    align: PopupAlign;
    sideOffset?: number;
    alignOffset?: number;
    collisionPadding?: number;
    flip?: boolean;
};
export declare function placementStyle(anchorName: string, { side, align, sideOffset, alignOffset, collisionPadding, flip, }: PopupPlacement): CSSProperties;
export declare function popupStateAttributes(engine: Pick<PopoverEngine<never>, 'open' | 'side' | 'align'>): {
    open: boolean;
    closed: boolean;
    side: PopupSide | undefined;
    align: PopupAlign | undefined;
};

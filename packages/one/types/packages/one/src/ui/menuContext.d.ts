import { type PointerEvent, type RefObject, type SyntheticEvent } from 'react';
import { type ChangeDetails } from "./primitives/changeDetails.js";
import type { aimAt } from "./primitives/hoverBridge.js";
import type { PopoverEngine, PopupAlign, PopupSide } from "./primitives/popover.js";
import type { Orientation } from "./primitives/roving.js";
import type { Typeahead } from "./primitives/typeahead.js";
export type MenuOpenChangeReason = 'trigger-press' | 'trigger-hover' | 'cancel-open' | 'item-press' | 'outside-press' | 'escape-key' | 'focus-out' | 'list-navigation' | 'imperative-action';
export type MenuOpenChangeDetails = ChangeDetails<MenuOpenChangeReason>;
export type MenuValueChangeDetails = ChangeDetails<'item-press'>;
export type MenuActions = {
    close: () => void;
};
export type MenuSide = PopupSide;
export type MenuAlign = PopupAlign;
export type OpenFocus = 'first' | 'last' | 'popup' | 'none';
export type SubmenuSlot = {
    open: (triggerId: string, close: () => void) => () => void;
    closeOthers: (triggerId: string | undefined) => void;
    aim: (heading: (x: number, y: number, t: number) => boolean) => void;
    aiming: (x: number, y: number, t: number, rest: () => void) => boolean;
    isAiming: () => boolean;
    land: () => void;
};
export type MenuContextValue = Omit<PopoverEngine<MenuOpenChangeReason>, 'setPending' | 'show'> & {
    commandTarget: Element | null | undefined;
    directionSource: PopoverEngine<MenuOpenChangeReason>['triggerRef'];
    setCommandTarget: (target: Element | null) => void;
    setPending: (reason: MenuOpenChangeReason, event: SyntheticEvent | undefined, focus?: OpenFocus) => void;
    show: (reason: MenuOpenChangeReason, event: SyntheticEvent | undefined, focus: OpenFocus) => void;
    closeAll: (reason: MenuOpenChangeReason, event: SyntheticEvent | undefined) => void;
    submenu: SubmenuSlot;
    typeahead: Typeahead;
    nested: boolean;
    popupElement: RefObject<HTMLElement | null>;
};
export declare const MenuContext: import("react").Context<MenuContextValue | null>;
export declare function useMenu(): MenuContextValue;
export type MenubarContextValue = {
    orientation: Orientation;
    disabled: boolean;
    register: (triggerId: string, menu: Pick<MenuContextValue, 'show' | 'close'>) => () => void;
    opened: (triggerId: string, open: boolean) => void;
    switchTo: (triggerId: string, event: PointerEvent) => void;
    leave: (aim?: ReturnType<typeof aimAt>) => void;
    step: (triggerId: string, by: 1 | -1, event: SyntheticEvent) => void;
};
export declare const MenubarContext: import("react").Context<MenubarContextValue | null>;

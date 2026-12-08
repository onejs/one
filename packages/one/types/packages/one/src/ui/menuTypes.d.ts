import type { SFSymbolName } from "../platform/types.js";
import type { MenuActions, MenuAlign, MenuOpenChangeDetails, MenuSide, MenuValueChangeDetails } from "./menuContext.js";
import type { PartProps } from "./parts.js";
import type { PopupPresentation } from "./primitives/popover.js";
import type { Orientation } from "./primitives/roving.js";
import type { ReactNode, Ref } from 'react';
export type TriggerState = {
    open: boolean;
    disabled: boolean;
};
export type PopupState = {
    open: boolean;
    side: MenuSide | undefined;
    align: MenuAlign | undefined;
};
export type ItemState = {
    highlighted: boolean;
    disabled: boolean;
    destructive: boolean;
};
export type CheckableItemState = Omit<ItemState, 'destructive'> & {
    checked: boolean;
};
export type MenuRootProps = {
    presentation?: PopupPresentation;
    open?: boolean;
    defaultOpen?: boolean;
    onOpenChange?: (open: boolean, details: MenuOpenChangeDetails) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    actionsRef?: Ref<MenuActions>;
    children: ReactNode;
};
export type MenuTriggerProps = PartProps<TriggerState>;
export type MenubarState = {
    orientation: Orientation;
    hasSubmenuOpen: boolean;
};
export type MenubarProps = PartProps<MenubarState> & {
    orientation?: Orientation;
    loopFocus?: boolean;
    disabled?: boolean;
};
export type MenuPopupProps = PartProps<PopupState> & {
    side?: MenuSide;
    align?: MenuAlign;
    sideOffset?: number;
    alignOffset?: number;
    collisionPadding?: number;
};
export type MenuArrowProps = PartProps<PopupState>;
export type MenuGroupProps = PartProps<object>;
export type MenuRadioGroupProps = PartProps<object> & {
    value: string | undefined;
    onValueChange: (value: string, details: MenuValueChangeDetails) => void;
};
type ItemOwnProps = {
    disabled?: boolean;
    closeOnClick?: boolean;
    label?: string;
};
export type MenuItemProps = PartProps<ItemState> & ItemOwnProps & {
    destructive?: boolean;
    command?: string;
};
export type MenuCheckboxItemProps = PartProps<CheckableItemState> & ItemOwnProps & {
    checked: boolean;
    onCheckedChange: (checked: boolean, details: MenuValueChangeDetails) => void;
};
export type MenuRadioItemProps = PartProps<CheckableItemState> & ItemOwnProps & {
    value: string;
};
export type MenuItemIndicatorProps = PartProps<CheckableItemState>;
export type MenuItemIconProps = PartProps<object> & {
    ios?: {
        name: SFSymbolName;
    };
};
export type MenuItemSubtitleProps = PartProps<object>;
export type SubmenuTriggerState = {
    open: boolean;
    highlighted: boolean;
    disabled: boolean;
};
export type MenuSubmenuRootProps = Omit<MenuRootProps, 'actionsRef' | 'presentation' | 'open' | 'defaultOpen'>;
export type MenuSubmenuTriggerProps = PartProps<SubmenuTriggerState> & Omit<ItemOwnProps, 'closeOnClick'>;
export type ContextMenuTriggerState = {
    open: boolean;
};
export type ContextMenuTriggerProps = PartProps<ContextMenuTriggerState>;
export {};

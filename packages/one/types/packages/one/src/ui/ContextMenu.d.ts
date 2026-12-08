
import type { ContextMenuTriggerProps } from "./menuTypes.js";
export { Root, Popup, Arrow, Item, CheckboxItem, RadioGroup, RadioItem, Group, GroupLabel, Separator, RadioItemIndicator, CheckboxItemIndicator, ItemIcon, ItemSubtitle, SubmenuRoot, SubmenuTrigger, } from "./Menu.js";
export type { MenuActions as ContextMenuActions, MenuOpenChangeDetails as ContextMenuOpenChangeDetails, MenuValueChangeDetails as ContextMenuValueChangeDetails, PopupState, ItemState, CheckableItemState, } from "./Menu.js";
export type { ContextMenuTriggerState as TriggerState } from "./menuTypes.js";
export declare function Trigger({ children, ...props }: ContextMenuTriggerProps): import("react").JSX.Element;

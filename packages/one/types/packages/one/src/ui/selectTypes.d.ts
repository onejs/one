import type { PartProps } from "./parts.js";
import type { ChangeDetails } from "./primitives/changeDetails.js";
import type { PopupAlign, PopupPresentation, PopupSide } from "./primitives/popover.js";
import type { ReactNode, Ref } from 'react';
export type SelectOpenChangeReason = 'trigger-press' | 'item-press' | 'outside-press' | 'escape-key' | 'focus-out' | 'cancel-open' | 'window-resize' | 'imperative-action';
export type SelectValueChangeReason = 'item-press' | 'typeahead' | 'autofill' | 'form-reset';
export type SelectOpenChangeDetails = ChangeDetails<SelectOpenChangeReason>;
export type SelectValueChangeDetails = ChangeDetails<SelectValueChangeReason>;
export type SelectActions = {
    close: () => void;
};
export type SelectItems = Readonly<Record<string, ReactNode>> | readonly {
    value: string;
    label: ReactNode;
}[];
export type SelectValue<Multiple extends boolean> = Multiple extends true ? string[] : string | null;
export type SelectRootProps<Multiple extends boolean> = {
    value?: SelectValue<Multiple>;
    defaultValue?: SelectValue<Multiple>;
    onValueChange?: (value: SelectValue<Multiple>, details: SelectValueChangeDetails) => void;
    multiple?: Multiple;
    open?: boolean;
    defaultOpen?: boolean;
    onOpenChange?: (open: boolean, details: SelectOpenChangeDetails) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    actionsRef?: Ref<SelectActions>;
    items?: SelectItems;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    name?: string;
    form?: string;
    modal?: boolean;
    presentation?: PopupPresentation;
    children: ReactNode;
};
export declare function listSelectItems(items: SelectItems): readonly {
    value: string;
    label: ReactNode;
}[];
export declare function lookupItem(items: SelectItems | undefined, value: string): ReactNode;
export declare function toValueList(value: string | string[] | null | undefined): string[] | undefined;
export type SelectLabelState = {
    disabled: boolean;
};
export type SelectTriggerState = {
    open: boolean;
    disabled: boolean;
    readOnly: boolean;
    placeholder: boolean;
};
export type SelectValueState = {
    placeholder: boolean;
};
export type SelectPopupState = {
    open: boolean;
    side: PopupSide | 'none' | undefined;
    align: PopupAlign | undefined;
};
export type SelectScrollArrowState = {
    direction: 'up' | 'down';
};
export type SelectItemState = {
    selected: boolean;
    highlighted: boolean;
    disabled: boolean;
};
export type SelectValueProps = Omit<PartProps<SelectValueState>, 'children'> & {
    placeholder?: ReactNode;
    children?: ReactNode | ((value: string | string[] | null) => ReactNode);
};
export type SelectPopupProps = PartProps<SelectPopupState> & {
    side?: PopupSide;
    align?: PopupAlign;
    sideOffset?: number;
    alignOffset?: number;
    collisionPadding?: number;
    alignItemWithTrigger?: boolean;
};
export type SelectItemProps = Omit<PartProps<SelectItemState>, 'value' | 'label'> & {
    value: string;
    disabled?: boolean;
    label?: string;
};

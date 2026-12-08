import type { ChangeDetails } from "./primitives/changeDetails.js";
import type { Orientation } from "./primitives/roving.js";
export type AccordionOrientation = Orientation;
export type AccordionValueChangeReason = 'trigger-press';
export type AccordionValueChangeDetails = ChangeDetails<AccordionValueChangeReason>;
export type AccordionState = {
    value: string[];
    disabled: boolean;
    orientation: AccordionOrientation;
};
export type AccordionItemState = AccordionState & {
    open: boolean;
};
export type AccordionPanelState = AccordionItemState;
export type AccordionRootOwnProps = {
    value?: string[];
    defaultValue?: string[];
    onValueChange?: (value: string[], details: AccordionValueChangeDetails) => void;
    multiple?: boolean;
    disabled?: boolean;
    orientation?: AccordionOrientation;
    loopFocus?: boolean;
    keepMounted?: boolean;
};
export type AccordionItemOwnProps = {
    value?: string;
    disabled?: boolean;
    onOpenChange?: (open: boolean, details: AccordionValueChangeDetails) => void;
};
export type AccordionPanelOwnProps = {
    keepMounted?: boolean;
};

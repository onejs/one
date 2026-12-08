import type { ChangeDetails } from "./primitives/changeDetails.js";
export type CollapsibleOpenChangeReason = 'trigger-press';
export type CollapsibleOpenChangeDetails = ChangeDetails<CollapsibleOpenChangeReason>;
export type CollapsibleState = {
    open: boolean;
    disabled: boolean;
};
export type CollapsiblePanelState = CollapsibleState;
export type CollapsibleRootOwnProps = {
    open?: boolean;
    defaultOpen?: boolean;
    onOpenChange?: (open: boolean, details: CollapsibleOpenChangeDetails) => void;
    disabled?: boolean;
};
export type CollapsiblePanelOwnProps = {
    keepMounted?: boolean;
};

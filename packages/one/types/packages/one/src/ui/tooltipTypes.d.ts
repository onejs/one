import type { ChangeDetails } from "./primitives/changeDetails.js";
import type { ReactNode, Ref } from 'react';
export type TooltipOpenChangeReason = 'trigger-hover' | 'trigger-focus' | 'trigger-press' | 'escape-key' | 'disabled' | 'imperative-action';
export type TooltipOpenChangeDetails = ChangeDetails<TooltipOpenChangeReason>;
export type TooltipActions = {
    close: () => void;
};
export declare const TOOLTIP_DELAY = 600;
export declare const TOOLTIP_CLOSE_DELAY = 0;
export declare const TOOLTIP_TIMEOUT = 400;
export type TooltipDelays = {
    delay?: number;
    closeDelay?: number;
    restDelay?: number;
};
export type TooltipProviderProps = TooltipDelays & {
    timeout?: number;
    children?: ReactNode;
};
export type TooltipRootOwnProps = TooltipDelays & {
    onOpenChange?: (open: boolean, details: TooltipOpenChangeDetails) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    actionsRef?: Ref<TooltipActions>;
    disabled?: boolean;
    disableHoverablePopup?: boolean;
    children?: ReactNode;
};

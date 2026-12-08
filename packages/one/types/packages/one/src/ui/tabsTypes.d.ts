import type { PartProps } from "./parts.js";
import type { ChangeDetails } from "./primitives/changeDetails.js";
import type { Orientation } from "./primitives/roving.js";
export type TabsOrientation = Orientation;
export type TabsValueChangeReason = 'tab-press' | 'keyboard';
export type TabsValueChangeDetails = ChangeDetails<TabsValueChangeReason>;
export type TabsState = {
    orientation: TabsOrientation;
};
export type TabsTabState = TabsState & {
    active: boolean;
    disabled: boolean;
};
export type TabsPanelState = TabsState & {
    hidden: boolean;
};
export type TabsRootOwnProps = {
    value?: string;
    defaultValue?: string;
    onValueChange?: (value: string, details: TabsValueChangeDetails) => void;
    orientation?: TabsOrientation;
};
export type TabsListOwnProps = {
    activateOnFocus?: boolean;
    loopFocus?: boolean;
};
export type TabsTabOwnProps = {
    value: string;
    disabled?: boolean;
    onClose?: (event: Event) => void;
    closeLabel?: string;
};
export type TabsPanelOwnProps = {
    value: string;
    keepMounted?: boolean;
};
export type TabsRootProps = Omit<PartProps<TabsState>, keyof TabsRootOwnProps> & TabsRootOwnProps;
export type TabsListProps = PartProps<TabsState> & TabsListOwnProps;
export type TabsTabProps = Omit<PartProps<TabsTabState>, keyof TabsTabOwnProps> & TabsTabOwnProps;
export type TabsPanelProps = Omit<PartProps<TabsPanelState>, keyof TabsPanelOwnProps> & TabsPanelOwnProps;

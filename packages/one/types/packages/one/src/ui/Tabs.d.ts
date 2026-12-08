import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import type { TabsListProps, TabsPanelProps, TabsRootProps, TabsState, TabsTabProps } from "./tabsTypes.js";
export type { TabsListProps, TabsOrientation, TabsPanelProps, TabsPanelState, TabsRootProps, TabsState, TabsTabProps, TabsTabState, TabsValueChangeDetails, TabsValueChangeReason, } from "./tabsTypes.js";
export declare function Root({ value: valueProp, defaultValue, onValueChange, orientation, ...props }: TabsRootProps): ReactElement;
export declare function List({ activateOnFocus, loopFocus, ...props }: TabsListProps): ReactElement;
export declare function Tab({ value, disabled, onClose, closeLabel, ...props }: TabsTabProps): ReactElement;
export declare function Indicator(props: PartProps<TabsState>): ReactElement | null;
export declare function Panel({ value, keepMounted, ...props }: TabsPanelProps): ReactElement | null;
